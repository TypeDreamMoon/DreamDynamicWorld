// Copyright DreamMoon. All Rights Reserved.

// The Dream World Panel: which settings it has, what it edits and what it never does. None of it draws anything. Its
// assets are its own, in /Game/DreamWorldPanelTest, and gone again when a test ends (one is saved, to have its file there).

#include "DreamTuningPanel.h"
#include "DreamTuningSettings.h"
#include "DreamSky.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamWeatherCloudPaint.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "IDetailTreeNode.h"
#include "IDetailsView.h"
#include "IPropertyRowGenerator.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "PropertyPath.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/StructuredArchive.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWorld::Tuning::PanelTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	static const TCHAR* const Folder = TEXT("/Game/DreamWorldPanelTest/");

	static FString PathOf(const TCHAR* Name)
	{
		return FString(Folder) + Name;
	}

	static const FCard& CardOf(FName Member)
	{
		return *GetCards().FindByPredicate([Member](const FCard& C) { return C.Member == Member; });
	}

	/** A new level in the editor and the test's own settings; the level and the test's assets are gone afterwards. */
	struct FTestLevel
	{
		UWorld* World = nullptr;
		TStrongObjectPtr<UDreamTuningSettings> Settings;
		const TArray<FString> UsersFavourites = GetDefault<UDreamTuningSettings>()->Favourites;

		FTestLevel()
			: Settings(NewObject<UDreamTuningSettings>())
		{
			// (Its user's own are in a new object too: they are the class' defaults.)
			Settings->Favourites.Reset();
			Settings->FlarePresets.Reset();
			GEditor->ResetTransaction(FText::FromString(TEXT("Dream World Panel test")));
			World = FAutomationEditorCommonUtils::CreateNewMap();
		}

		~FTestLevel()
		{
			FAutomationEditorCommonUtils::CreateNewMap();
			GEditor->ResetTransaction(FText::FromString(TEXT("Dream World Panel test")));
			TArray<UObject*> Made;
			ForEachObjectOfClass(UObject::StaticClass(), [&Made](UObject* Object)
			{
				if (Object->IsAsset() && Object->GetPackage()->GetName().StartsWith(Folder))
				{
					Made.Add(Object);
				}
			});
			for (UObject* Object : Made)
			{
				Discard(*Object);
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			const FString Directory = FPackageName::LongPackageNameToFilename(Folder);
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		}

		/** Out of memory with it at the next collection, and, unless its file is to stay, out of the asset registry. */
		static void Discard(UObject& Object, bool bFileStays = false)
		{
			UPackage* Package = Object.GetPackage();
			if (!bFileStays)
			{
				FAssetRegistryModule::AssetDeleted(&Object);
			}
			Object.ClearFlags(RF_Public | RF_Standalone);
			Object.MarkAsGarbage();
			Package->SetDirtyFlag(false);
			Package->MarkAsGarbage();
		}

		ADreamSky* AddSky() const
		{
			FActorSpawnParameters Parameters;
			Parameters.ObjectFlags |= RF_Transactional;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return GEditor->GetEditorWorldContext().World()->SpawnActor<ADreamSky>(Parameters);
		}

		/** A style in the project, not saved. */
		UDreamSkyStyle* AddStyle(const TCHAR* Name) const
		{
			UPackage* Package = CreatePackage(*PathOf(Name));
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(Package, Name, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Style);
			return Style;
		}

		static void Use(ADreamSky& Sky, UDreamSkyStyle* Style)
		{
			Sky.Style = Style;
			Sky.RefreshOverrides();
		}

		/** A level override that touches the style: the sky then shows a private copy of it. */
		static void Override(ADreamSky& Sky)
		{
			Sky.LightOverrides.bOverride_SunDiskSize = true;
			Sky.RefreshOverrides();
		}
	};

	/** An object's own property rows, as a details view makes them. */
	struct FRows
	{
		TSharedRef<IPropertyRowGenerator> Generator;

		explicit FRows(UObject* Object)
			: Generator(FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreatePropertyRowGenerator(FPropertyRowGeneratorArgs()))
		{
			Generator->SetObjects({ Object });
		}

		TSharedPtr<IPropertyHandle> Find(const FString& Path) const
		{
			TArray<TSharedRef<IDetailTreeNode>> Nodes = Generator->GetRootTreeNodes();
			while (!Nodes.IsEmpty())
			{
				const TSharedRef<IDetailTreeNode> Node = Nodes.Pop();
				const TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
				if (Handle && Handle->IsValidHandle() && Handle->GeneratePathToProperty() == Path)
				{
					return Handle;
				}
				TArray<TSharedRef<IDetailTreeNode>> Children;
				Node->GetChildren(Children, true);
				Nodes.Append(Children);
			}
			return nullptr;
		}
	};

	/** A property of a style, as it is saved. */
	static TArray<uint8> SavedBytes(const FProperty& Property, const UDreamSkyStyle& Style)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes, true);
		FObjectAndNameAsStringProxyArchive Archive(Writer, false);
		Property.SerializeItem(FStructuredArchiveFromArchive(Archive).GetSlot(), const_cast<void*>(Property.ContainerPtrToValuePtr<void>(&Style)));
		return Bytes;
	}

	/**
	 * What differs between two styles, of everything saved in them, to the byte. (Not FProperty::Identical: the curves' keys
	 * have handles that are never saved, and a copy gets its own.)
	 */
	static FString Differences(const UDreamSkyStyle& A, const UDreamSkyStyle& B)
	{
		TArray<FString> Names;
		for (TFieldIterator<FProperty> It(UDreamSkyStyle::StaticClass()); It; ++It)
		{
			if (SavedBytes(**It, A) != SavedBytes(**It, B))
			{
				Names.Add(It->GetName());
			}
		}
		return FString::Join(Names, TEXT(" "));
	}

	/** The settings a details view shows, in order (the members of the card's struct alone). */
	static TArray<FName> Displayed(const IDetailsView& View, FName Member)
	{
		TArray<FName> Names;
		for (const FPropertyPath& Path : View.GetPropertiesInOrderDisplayed())
		{
			const FProperty* Leaf = Path.IsValid() ? Path.GetLeafMostProperty().Property.Get() : nullptr;
			if (Leaf && Leaf->GetOwnerStruct() == StructOf(CardOf(Member), UDreamSkyStyle::StaticClass()))
			{
				Names.Add(Leaf->GetFName());
			}
		}
		return Names;
	}

	static FString Join(const TArray<FName>& Names)
	{
		return FString::JoinBy(Names, TEXT(" "), [](const FName& Name) { return Name.ToString(); });
	}

	/** A console variable with nothing on it but its default, and put back as it was afterwards. */
	struct FPlainVariable
	{
		IConsoleVariable* Variable;
		FString Value;
		EConsoleVariableFlags By;

		explicit FPlainVariable(const TCHAR* Name)
			: Variable(IConsoleManager::Get().FindConsoleVariable(Name))
			, Value(Variable->GetString())
			, By(EConsoleVariableFlags(uint32(Variable->GetFlags()) & uint32(ECVF_SetByMask)))
		{
			Clear();
		}

		~FPlainVariable()
		{
			Clear();
			if (By != ECVF_SetByConstructor)
			{
				Variable->Set(*Value, By);
			}
		}

		void Clear() const
		{
			for (int32 Round = 0; Round < 16 && SetBy() != ECVF_SetByConstructor; ++Round)
			{
				Variable->Unset(SetBy());
			}
		}

		EConsoleVariableFlags SetBy() const
		{
			return EConsoleVariableFlags(uint32(Variable->GetFlags()) & uint32(ECVF_SetByMask));
		}
	};

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningCatalogTest, "DreamWorld.Tuning.Catalog", Flags)
	bool FDreamTuningCatalogTest::RunTest(const FString& Parameters)
	{
		const UClass* Style = UDreamSkyStyle::StaticClass();
		const TArray<FCard>& Cards = GetCards();

		// Every setting of the lens' is on one card, once.
		for (const FString& Fault : FindFaults(Cards, Style))
		{
			AddError(Fault);
		}
		int32 Settings = 0;
		for (const FCard& Card : Cards)
		{
			Settings += Card.Common.Num() + Card.Advanced.Num();
			TestTrue(FString::Printf(TEXT("%s is on the lens page"), *Card.Member.ToString()), Card.Category == ECategory::Lens);
		}
		TestEqual(TEXT("the lens' cards"), Cards.Num(), 9);
		const TArray<FName> Unconnected = FindUnconnected(Cards, Style);
		AddInfo(FString::Printf(TEXT("connected: %d settings on %d cards; not connected, and not counted as covered: %d members of the style"),
			Settings, Cards.Num(), Unconnected.Num()));
		TestTrue(TEXT("what is not connected is told apart from what is"), Unconnected.Contains(FName(TEXT("Rainbow"))) && Unconnected.Contains(FName(TEXT("LightShafts")))
			&& Unconnected.Contains(FName(TEXT("HeatHaze"))) && !Unconnected.Contains(FName(TEXT("LensFlare"))) && !Unconnected.Contains(FName(TEXT("LightPillars"))));

		TestEqual(TEXT("the categories"), int32(ECategory::Count), 13);
		for (int32 Index = 0; Index < int32(ECategory::Count); ++Index)
		{
			const ECategory Category = ECategory(Index);
			TestFalse(FString::Printf(TEXT("category %d has a name"), Index), CategoryName(Category).IsEmpty());
			TestEqual(FString::Printf(TEXT("category %d is connected"), Index), IsConnected(Category), Category == ECategory::Lens);
		}

		// Each way of getting it wrong is found, and as what it is.
		auto Finds = [this, &Cards, Style](const TCHAR* What, const TCHAR* Fault, TFunctionRef<void(TArray<FCard>&)> Break)
		{
			TArray<FCard> Broken = Cards;
			Break(Broken);
			const TArray<FString> Faults = FindFaults(Broken, Style);
			TestTrue(FString::Printf(TEXT("%s: \"%s\" is found (%s)"), What, Fault, *FString::Join(Faults, TEXT("; "))), Faults.Contains(Fault));
		};
		Finds(TEXT("a setting left out"), TEXT("LensFlare.Halo is not sorted"), [](TArray<FCard>& C) { C[0].Advanced.Remove(FName(TEXT("Halo"))); });
		Finds(TEXT("a setting twice"), TEXT("LensFlare.Intensity is on its card twice"), [](TArray<FCard>& C) { C[0].Advanced.Add(FName(TEXT("Intensity"))); });
		Finds(TEXT("a wrong name"), TEXT("LensFlare.Glow is no setting"), [](TArray<FCard>& C) { C[0].Common.Add(FName(TEXT("Glow"))); });
		Finds(TEXT("a card left out"), TEXT("ScreenFrost has no card"), [](TArray<FCard>& C)
		{
			C.RemoveAll([](const FCard& Card) { return Card.Member == FName(TEXT("ScreenFrost")); });
		});
		Finds(TEXT("light pillars left out"), TEXT("LightPillars has no card"), [](TArray<FCard>& C)
		{
			C.RemoveAll([](const FCard& Card) { return Card.Member == FName(TEXT("LightPillars")); });
		});
		Finds(TEXT("a card twice"), TEXT("LensFlare has two cards"), [](TArray<FCard>& C) { const FCard First = C[0]; C.Add(First); });
		Finds(TEXT("a card of nothing"), TEXT("LensGlow is no struct of the style"), [](TArray<FCard>& C) { C[0].Member = TEXT("LensGlow"); });
		Finds(TEXT("a wrong switch"), TEXT("LensDirt.Intensity does not turn its effect on, or is not among its common settings"), [](TArray<FCard>& C)
		{
			C.FindByPredicate([](const FCard& Card) { return Card.Member == FName(TEXT("LensDirt")); })->Switch = TEXT("Intensity");
		});

		// The variables that can be in their way: all of them, and each one's default leaves the settings alone.
		TSet<FString> Listed;
		for (const FCard& Card : Cards)
		{
			for (const FVariable& Variable : Card.Variables)
			{
				Listed.Add(Variable.Name);
				IConsoleVariable* Found = IConsoleManager::Get().FindConsoleVariable(Variable.Name);
				if (TestNotNull(Variable.Name, Found))
				{
					TestFalse(FString::Printf(TEXT("%s at its default, %s, is not in the way"), Variable.Name, *Found->GetDefaultValue()),
						Variable.Overrides(FCString::Atof(*Found->GetDefaultValue())));
				}
			}
		}
		for (const TCHAR* Prefix : { TEXT("DreamSky.Lens"), TEXT("DreamSky.Screen"), TEXT("DreamSky.LightPillars") })
		{
			IConsoleManager::Get().ForEachConsoleObjectThatStartsWith(FConsoleObjectVisitor::CreateLambda([this, &Listed](const TCHAR* Name, IConsoleObject* Object)
			{
				if (Object && Object->AsVariable())
				{
					TestTrue(FString::Printf(TEXT("%s is on a card"), Name), Listed.Contains(Name));
				}
			}), Prefix);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningSourceTest, "DreamWorld.Tuning.Source", Flags)
	bool FDreamTuningSourceTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene;
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Source"));
		FTestLevel::Use(*Sky, Style);
		FTestLevel::Override(*Sky);
		FModel Model(Scene.Settings.Get());
		TestTrue(TEXT("with a level override, the sky shows a copy of its style"), Sky->GetEffectiveStyle() && Sky->GetEffectiveStyle() != Style);
		TestTrue(TEXT("the panel works on the style itself, and it can be edited"), Model.GetSky() == Sky && Model.GetStyle() == Style && Model.CanEdit());

		// A setting changed from its row, undone, redone and reset: the style changes, and the copy follows.
		const FRows Rows(Style);
		const TSharedPtr<IPropertyHandle> Intensity = Rows.Find(TEXT("LensFlare.Intensity"));
		if (!TestTrue(TEXT("the intensity's row"), Intensity.IsValid()))
		{
			return false;
		}
		auto Both = [this, Sky, Style](const TCHAR* What, float Expected)
		{
			TestEqual(FString::Printf(TEXT("%s: the style"), What), Style->LensFlare.Intensity, Expected);
			const UDreamSkyStyle* Copy = Sky->GetEffectiveStyle();
			TestTrue(FString::Printf(TEXT("%s: the sky still shows a copy"), What), Copy && Copy != Style);
			TestEqual(FString::Printf(TEXT("%s: the copy"), What), Copy->LensFlare.Intensity, Expected);
			TestEqual(FString::Printf(TEXT("%s: the class defaults stay as they are"), What), GetDefault<UDreamSkyStyle>()->LensFlare.Intensity, 1.0f);
		};
		Both(TEXT("before"), 1.0f);
		TestFalse(TEXT("before: it is not modified"), FModel::IsModified(*Style, CardOf(TEXT("LensFlare")), TEXT("Intensity")));
		Style->GetPackage()->SetDirtyFlag(false);
		TestTrue(TEXT("the row takes a value"), Intensity->SetValue(2.5f) == FPropertyAccess::Success);
		Both(TEXT("changed"), 2.5f);
		TestTrue(TEXT("changed: it is modified, and the style has to be saved"), FModel::IsModified(*Style, CardOf(TEXT("LensFlare")), TEXT("Intensity")) && Model.IsStyleUnsaved());
		TestTrue(TEXT("undo"), GEditor->UndoTransaction());
		Both(TEXT("undone"), 1.0f);
		TestTrue(TEXT("redo"), GEditor->RedoTransaction());
		Both(TEXT("redone"), 2.5f);
		// (Its row again: an undo rebuilds them.)
		const FRows After(Style);
		if (const TSharedPtr<IPropertyHandle> Again = After.Find(TEXT("LensFlare.Intensity")); TestTrue(TEXT("the intensity's row again"), Again.IsValid()))
		{
			TestTrue(TEXT("it can be reset"), Again->CanResetToDefault());
			Again->ResetToDefault();
		}
		Both(TEXT("reset"), 1.0f);

		// The same from a switch, on and off.
		const FCard& Dirt = CardOf(TEXT("LensDirt"));
		TestTrue(TEXT("lens dirt is off"), Model.IsOn(Dirt).IsSet() && !Model.IsOn(Dirt).GetValue());
		TestTrue(TEXT("it turns on"), Model.SetOn(Model.GetTarget(), Dirt, true));
		TestTrue(TEXT("on: the style and the copy"), Style->LensDirt.bEnabled && Sky->GetEffectiveStyle()->LensDirt.bEnabled && Model.IsOn(Dirt).Get(false));
		GEditor->UndoTransaction();
		TestTrue(TEXT("undone: the style and the copy"), !Style->LensDirt.bEnabled && !Sky->GetEffectiveStyle()->LensDirt.bEnabled && !Model.IsOn(Dirt).Get(true));
		GEditor->RedoTransaction();
		TestTrue(TEXT("redone: the style and the copy"), Style->LensDirt.bEnabled && Sky->GetEffectiveStyle()->LensDirt.bEnabled);
		TestTrue(TEXT("light pillars are on as they come"), Model.IsOn(CardOf(TEXT("LightPillars"))).Get(false));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningFlareTest, "DreamWorld.Tuning.Flare", Flags)
	bool FDreamTuningFlareTest::RunTest(const FString& Parameters)
	{
		using EPreset = EDreamSkyLensFlarePreset;
		FTestLevel Scene;
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Flare"));
		FTestLevel::Use(*Sky, Style);
		FModel Model(Scene.Settings.Get());
		const FCard& Flare = CardOf(TEXT("LensFlare"));
		// The switch and the preset always agree.
		auto Is = [this, &Model, &Flare, Style](const TCHAR* What, EPreset Expected)
		{
			TestTrue(FString::Printf(TEXT("%s: the preset is %s (expected %s)"), What, *UEnum::GetValueAsString(Style->LensFlare.Preset), *UEnum::GetValueAsString(Expected)),
				Style->LensFlare.Preset == Expected);
			TestEqual(FString::Printf(TEXT("%s: the switch"), What), Model.IsOn(Flare).Get(false), Expected != EPreset::None);
		};
		auto SetRow = [this, Style](EPreset Preset)
		{
			const FRows Rows(Style);
			const TSharedPtr<IPropertyHandle> Handle = Rows.Find(TEXT("LensFlare.Preset"));
			TestTrue(TEXT("the preset's row takes a value"), Handle && Handle->SetValue(uint8(Preset)) == FPropertyAccess::Success);
		};

		Is(TEXT("as it comes"), EPreset::None);
		TestTrue(TEXT("on, never used"), Model.SetOn(Model.GetTarget(), Flare, true));
		Is(TEXT("on, never used"), EPreset::Natural);
		SetRow(EPreset::Stylized);
		Is(TEXT("another preset"), EPreset::Stylized);
		Model.SetOn(Model.GetTarget(), Flare, false);
		Is(TEXT("off"), EPreset::None);
		Model.SetOn(Model.GetTarget(), Flare, true);
		Is(TEXT("on again"), EPreset::Stylized);
		GEditor->UndoTransaction();
		Is(TEXT("undone"), EPreset::None);
		GEditor->UndoTransaction();
		Is(TEXT("undone twice"), EPreset::Stylized);
		GEditor->RedoTransaction();
		GEditor->RedoTransaction();
		Is(TEXT("both redone"), EPreset::Stylized);
		// Off from its own row: the one it had is remembered all the same.
		SetRow(EPreset::Anamorphic);
		SetRow(EPreset::None);
		Is(TEXT("None picked"), EPreset::None);
		Model.SetOn(Model.GetTarget(), Flare, true);
		Is(TEXT("on after None was picked"), EPreset::Anamorphic);

		// Each style has its own, kept when the asset is renamed, and nonsense in the settings file is not used.
		Model.SetOn(Model.GetTarget(), Flare, false);
		UDreamSkyStyle* Other = Scene.AddStyle(TEXT("DS_FlareOther"));
		TestTrue(TEXT("another style has its own last preset"), Model.GetFlarePresetToTurnOn(*Other) == EPreset::Natural && Model.GetFlarePresetToTurnOn(*Style) == EPreset::Anamorphic);
		const FString OldPath = Style->GetPathName();
		Style->Rename(TEXT("DS_FlareRenamed"), CreatePackage(*PathOf(TEXT("DS_FlareRenamed"))), REN_DontCreateRedirectors);
		FAssetRegistryModule::AssetRenamed(Style, OldPath);
		TestTrue(TEXT("renamed, the sky still has it and it can still be edited"), Model.GetStyle() == Style && Model.CanEdit());
		Model.SetOn(Model.GetTarget(), Flare, true);
		Is(TEXT("on after a rename"), EPreset::Anamorphic);
		for (const uint8 Nonsense : { uint8(0), uint8(4), uint8(200) })
		{
			Scene.Settings->FlarePresets.Add(Other->GetPathName(), EPreset(Nonsense));
			TestTrue(FString::Printf(TEXT("%d in the settings file is not used"), Nonsense), Model.GetFlarePresetToTurnOn(*Other) == EPreset::Natural);
		}
		TestTrue(TEXT("the user's own settings have nothing of this"), !GetDefault<UDreamTuningSettings>()->FlarePresets.Contains(Other->GetPathName())
			&& !GetDefault<UDreamTuningSettings>()->FlarePresets.Contains(Style->GetPathName()) && !GetDefault<UDreamTuningSettings>()->FlarePresets.Contains(OldPath));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningCopyTest, "DreamWorld.Tuning.Copy", Flags)
	bool FDreamTuningCopyTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene;
		ADreamSky* Sky = Scene.AddSky();
		FModel Model(Scene.Settings.Get());
		const FCard& Dirt = CardOf(TEXT("LensDirt"));

		// The plugin's own styles (and what they refer to): read-only, and not a byte of them changes.
		TArray<FAssetData> Plugins;
		IAssetRegistry::GetChecked().GetAssetsByClass(UDreamSkyStyle::StaticClass()->GetClassPathName(), Plugins, true);
		Plugins.RemoveAll([](const FAssetData& Asset) { return !Asset.PackageName.ToString().StartsWith(TEXT("/DreamDynamicWorld/")); });
		if (!TestTrue(TEXT("the plugin has a style"), !Plugins.IsEmpty()))
		{
			return false;
		}
		UDreamSkyStyle* Plugin = Cast<UDreamSkyStyle>(Plugins[0].GetAsset());
		if (!TestNotNull(TEXT("it loads"), Plugin))
		{
			return false;
		}
		// (The comparison below finds one key of one curve.)
		{
			TStrongObjectPtr<UDreamSkyStyle> Changed(DuplicateObject(Plugin, GetTransientPackage()));
			TestEqual(TEXT("what differs in a plain duplicate"), Differences(*Changed, *Plugin), FString());
			FRichCurve* Curve = Changed->ExposureEV100.GetRichCurve();
			TestTrue(TEXT("a curve with keys"), Curve && Curve->GetNumKeys() > 0);
			Curve->Keys[0].Value += 0.0001f;
			TestEqual(TEXT("what differs with one key changed a little"), Differences(*Changed, *Plugin), FString(TEXT("ExposureEV100")));
		}
		const FString PluginTable = Plugin->BakedSky.Table.ToString();
		TArray<FString> Files = { FPackageName::LongPackageNameToFilename(Plugin->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()) };
		if (!Plugin->BakedSky.Table.IsNull())
		{
			Files.Add(FPackageName::LongPackageNameToFilename(Plugin->BakedSky.Table.GetLongPackageName(), FPackageName::GetAssetPackageExtension()));
		}
		TArray<FMD5Hash> Hashes;
		for (const FString& File : Files)
		{
			Hashes.Add(FMD5Hash::HashFile(*File));
			TestTrue(FString::Printf(TEXT("%s is there"), *FPaths::GetCleanFilename(File)), Hashes.Last().IsValid());
		}
		const bool bPluginWasDirty = Plugin->GetPackage()->IsDirty();
		TStrongObjectPtr<UDreamSkyStyle> PluginBefore(DuplicateObject(Plugin, GetTransientPackage()));
		auto PluginUnchanged = [&](const TCHAR* When)
		{
			TestEqual(FString::Printf(TEXT("%s: what differs in the plugin's style"), When), Differences(*Plugin, *PluginBefore), FString());
			TestEqual(FString::Printf(TEXT("%s: it is as dirty as it was"), When), Plugin->GetPackage()->IsDirty(), bPluginWasDirty);
			for (int32 Index = 0; Index < Files.Num(); ++Index)
			{
				TestTrue(FString::Printf(TEXT("%s: %s is the same file"), When, *FPaths::GetCleanFilename(Files[Index])), FMD5Hash::HashFile(*Files[Index]) == Hashes[Index]);
			}
		};
		FTestLevel::Use(*Sky, Plugin);
		FTestLevel::Override(*Sky);
		TestTrue(TEXT("the plugin's style is read-only"), Model.GetStyle() == Plugin && Model.GetLock() == ELock::Plugin && !Model.CanEdit());
		TestFalse(TEXT("its switches do nothing"), Model.SetOn(Model.GetTarget(), Dirt, !Model.IsOn(Dirt).Get(false)));
		FTarget Pretended = Model.GetTarget();
		Pretended.Lock = ELock::None;
		TestFalse(TEXT("not even for one who thinks it is not locked"), Model.SetOn(Pretended, Dirt, !Model.IsOn(Dirt).Get(false)));
		PluginUnchanged(TEXT("locked"));

		// Copied: the sky has an exact copy, unsaved; undoing that gives it the plugin's back (and the asset stays).
		const FString First = PathOf(TEXT("DS_First"));
		const FOutcome Made = Model.CopyStyle(Model.GetTarget(), First);
		TestTrue(FString::Printf(TEXT("copied: %s"), *Made.Message.ToString()), Made.bOk);
		UDreamSkyStyle* Copy = Model.GetStyle();
		if (!TestTrue(TEXT("the sky has the copy"), Sky->Style == Copy && Copy != Plugin && Copy && Copy->GetPackage()->GetName() == First))
		{
			return false;
		}
		TestTrue(TEXT("it is an asset, and can be edited"), Copy->IsAsset() && Copy->HasAllFlags(RF_Public | RF_Standalone | RF_Transactional) && Model.CanEdit());
		TestEqual(TEXT("what differs in the copy"), Differences(*Copy, *Plugin), FString());
		TestEqual(TEXT("its baked sky table is the one it was copied with, not another"), Copy->BakedSky.Table.ToString(), PluginTable);
		TestTrue(TEXT("the copy and the level are not saved"), Model.IsStyleUnsaved() && Model.IsSkyUnsaved() && !FPackageName::DoesPackageExist(First));
		TestTrue(TEXT("what the sky shows comes from the copy"), Sky->GetEffectiveStyle() != Copy && Sky->GetEffectiveStyle() != Plugin);
		TestTrue(TEXT("a switch changes the copy alone"), Model.SetOn(Model.GetTarget(), Dirt, true) && Copy->LensDirt.bEnabled && Sky->GetEffectiveStyle()->LensDirt.bEnabled);
		PluginUnchanged(TEXT("copied and changed"));
		GEditor->UndoTransaction();
		TestFalse(TEXT("the switch undone"), Copy->LensDirt.bEnabled);
		GEditor->UndoTransaction();
		TestTrue(TEXT("the copy undone: the sky has the plugin's style again, read-only"), Sky->Style == Plugin && Model.GetLock() == ELock::Plugin);
		TestTrue(TEXT("and shows it (the copy it makes for the override is made from it)"),
			Sky->GetEffectiveStyle() && Sky->GetEffectiveStyle()->LensDirt.bEnabled == Plugin->LensDirt.bEnabled);
		TestTrue(TEXT("the new asset is still there"), IsValid(Copy) && FindObject<UDreamSkyStyle>(nullptr, *Copy->GetPathName()) == Copy);
		GEditor->RedoTransaction();
		TestTrue(TEXT("redone: the sky has the copy again"), Sky->Style == Copy && Model.CanEdit());
		// What the sky shows follows the style it has, both ways: told apart by a value only the copy has.
		Copy->LensDirt.Intensity = 7.0f;
		GEditor->UndoTransaction();
		TestTrue(TEXT("undone again, what the sky shows is the plugin's"), Sky->GetEffectiveStyle()->LensDirt.Intensity != 7.0f);
		GEditor->RedoTransaction();
		TestTrue(TEXT("redone again, it is the copy's"), Sky->GetEffectiveStyle()->LensDirt.Intensity == 7.0f);
		PluginUnchanged(TEXT("undone and redone"));

		// A name that is taken, in memory (by a style or anything else) or on disk: refused, and what is there stays.
		FOutcome Refused = Model.CopyStyle(Model.GetTarget(), First);
		TestTrue(FString::Printf(TEXT("refused, taken in memory: %s"), *Refused.Message.ToString()),
			!Refused.bOk && Sky->Style == Copy && FindObject<UDreamSkyStyle>(nullptr, *Copy->GetPathName()) == Copy && Copy->LensDirt.Intensity == 7.0f);
		const FString PaintingName = PathOf(TEXT("Painting"));
		UDreamCloudPainting* Painting = NewObject<UDreamCloudPainting>(CreatePackage(*PaintingName), TEXT("Painting"), RF_Public | RF_Standalone);
		Refused = Model.CopyStyle(Model.GetTarget(), PaintingName);
		TestTrue(TEXT("refused, taken by something else that the asset registry was not told of"), !Refused.bOk && IsValid(Painting) && Painting->GetPackage()->GetName() == PaintingName);
		const FString SavedName = PathOf(TEXT("DS_Saved"));
		const FString SavedFile = FPackageName::LongPackageNameToFilename(SavedName, FPackageName::GetAssetPackageExtension());
		{
			UDreamSkyStyle* Saved = Scene.AddStyle(TEXT("DS_Saved"));
			FSavePackageArgs Save;
			Save.TopLevelFlags = RF_Public | RF_Standalone;
			Save.SaveFlags = SAVE_NoError;
			TestTrue(TEXT("one is saved, to be on disk"), UPackage::SavePackage(Saved->GetPackage(), Saved, *SavedFile, Save));
			FTestLevel::Discard(*Saved, true);
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const FMD5Hash SavedHash = FMD5Hash::HashFile(*SavedFile);
		TestTrue(TEXT("it is only on disk"), SavedHash.IsValid() && !FindPackage(nullptr, *SavedName));
		Refused = Model.CopyStyle(Model.GetTarget(), SavedName);
		TestTrue(FString::Printf(TEXT("refused, taken on disk: %s"), *Refused.Message.ToString()),
			!Refused.bOk && Sky->Style == Copy && FMD5Hash::HashFile(*SavedFile) == SavedHash && !FindPackage(nullptr, *SavedName));
		for (const TCHAR* Wrong : { TEXT("/DreamDynamicWorld/Sky/DS_Mine"), TEXT("/Engine/DS_Mine"), TEXT("/Game/"), TEXT("/Game/Some Name"), TEXT("DS_Mine"), TEXT("") })
		{
			Refused = Model.CopyStyle(Model.GetTarget(), Wrong);
			TestTrue(FString::Printf(TEXT("refused, \"%s\": %s"), Wrong, *Refused.Message.ToString()), !Refused.bOk && !Refused.Message.IsEmpty() && Sky->Style == Copy);
		}
		const FString Suggested = Model.SuggestCopyName();
		TestTrue(FString::Printf(TEXT("the name suggested, %s, is free and in /Game"), *Suggested), Suggested.StartsWith(TEXT("/Game/")) && FModel::CheckCopyName(Suggested).IsEmpty());

		// With no style, the sky has the class defaults: read-only, and what is copied is a style of the same values.
		FTestLevel::Use(*Sky, nullptr);
		TStrongObjectPtr<UDreamSkyStyle> DefaultsBefore(NewObject<UDreamSkyStyle>());
		TestTrue(TEXT("with no style, the class defaults are shown, read-only"), Model.GetStyle() == GetDefault<UDreamSkyStyle>() && Model.GetLock() == ELock::Defaults);
		TestFalse(TEXT("their switches do nothing"), Model.SetOn(Model.GetTarget(), Dirt, true));
		const FTarget OfDefaults = Model.GetTarget();
		TestTrue(TEXT("and are copied"), Model.CopyStyle(OfDefaults, PathOf(TEXT("DS_FromDefaults"))).bOk);
		const UDreamSkyStyle* FromDefaults = Sky->Style;
		TestTrue(TEXT("to an asset that is no class default"), FromDefaults && FromDefaults->IsAsset() && !FromDefaults->IsTemplate() && Model.CanEdit());
		TestEqual(TEXT("what differs in it"), FromDefaults ? Differences(*FromDefaults, *GetDefault<UDreamSkyStyle>()) : FString(TEXT("(none)")), FString());
		TestEqual(TEXT("what differs in the class defaults"), Differences(*GetDefault<UDreamSkyStyle>(), *DefaultsBefore), FString());
		TestTrue(TEXT("what the panel showed before is not copied when that has changed"),
			!Model.CopyStyle(OfDefaults, PathOf(TEXT("DS_TooLate"))).bOk && !FindPackage(nullptr, *PathOf(TEXT("DS_TooLate"))) && Sky->Style == FromDefaults);
		GEditor->UndoTransaction();
		TestTrue(TEXT("undone: no style again"), !Sky->Style && Model.GetLock() == ELock::Defaults);

		// A style nothing would save.
		FTestLevel::Use(*Sky, NewObject<UDreamSkyStyle>(GetTransientPackage()));
		TestTrue(TEXT("a style that is no asset is read-only"), Model.GetLock() == ELock::NotAnAsset && !Model.SetOn(Model.GetTarget(), Dirt, true));
		TestTrue(TEXT("and can be copied to one"), Model.CopyStyle(Model.GetTarget(), PathOf(TEXT("DS_FromTransient"))).bOk && Sky->Style->IsAsset()
			&& !Sky->Style->HasAnyFlags(RF_Transient) && Model.CanEdit());
		PluginUnchanged(TEXT("at the end"));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningClosedTest, "DreamWorld.Tuning.UndoWhenClosed", Flags)
	bool FDreamTuningClosedTest::RunTest(const FString& Parameters)
	{
		// A copy undone and redone with the panel closed since: what the sky shows follows the style it has.
		FTestLevel Scene;
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Closed"));
		FTestLevel::Use(*Sky, Style);
		FTestLevel::Override(*Sky);
		{
			FModel Model(Scene.Settings.Get());
			TestTrue(TEXT("copied"), Model.CopyStyle(Model.GetTarget(), PathOf(TEXT("DS_ClosedCopy"))).bOk);
		}
		UDreamSkyStyle* Copy = Sky->Style;
		if (!TestTrue(TEXT("the sky has the copy"), Copy && Copy != Style))
		{
			return false;
		}
		// (Written without telling anyone: only a copy made afresh has them.)
		Style->LensDirt.Intensity = 3.0f;
		Copy->LensDirt.Intensity = 7.0f;
		GEditor->UndoTransaction();
		TestTrue(TEXT("undone: the sky has its old style"), Sky->Style == Style);
		TestEqual(TEXT("undone: and shows it"), Sky->GetEffectiveStyle()->LensDirt.Intensity, 3.0f);
		GEditor->RedoTransaction();
		TestTrue(TEXT("redone: the sky has the copy"), Sky->Style == Copy);
		TestEqual(TEXT("redone: and shows it"), Sky->GetEffectiveStyle()->LensDirt.Intensity, 7.0f);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningTargetTest, "DreamWorld.Tuning.Target", Flags)
	bool FDreamTuningTargetTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene;
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		const FCard& Dirt = CardOf(TEXT("LensDirt"));

		TestTrue(TEXT("no sky: nothing to edit, nothing shown"), Model->GetLock() == ELock::NoSky && !Model->GetStyle() && !Panel->FindView(TEXT("LensDirt")) && !Panel->IsEditingEnabled());
		TestTrue(TEXT("no sky: nothing is on, turned on or copied"), !Model->IsOn(Dirt).IsSet() && !Model->SetOn(Model->GetTarget(), Dirt, true)
			&& !Model->CopyStyle(Model->GetTarget(), PathOf(TEXT("DS_None"))).bOk && !FindPackage(nullptr, *PathOf(TEXT("DS_None"))));

		// Several skies: the one in charge, or the one chosen, and never the other.
		ADreamSky* A = Scene.AddSky();
		UDreamSkyStyle* StyleA = Scene.AddStyle(TEXT("DS_A"));
		FTestLevel::Use(*A, StyleA);
		AddExpectedMessage(TEXT("more than one Dream Sky"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		ADreamSky* B = Scene.AddSky();
		UDreamSkyStyle* StyleB = Scene.AddStyle(TEXT("DS_B"));
		FTestLevel::Use(*B, StyleB);
		Panel->Refresh();
		TestTrue(TEXT("two skies: the one in charge is shown"), Model->GetSkies().Num() == 2 && Model->GetSkyInCharge() == A && Model->GetSky() == A && Panel->GetTarget().Style == StyleA);
		const FTarget OnA = Panel->GetTarget();
		Model->ChooseSky(B);
		TestFalse(TEXT("another chosen: until the panel has taken that in, nothing can be edited"), Panel->IsEditingEnabled());
		TestFalse(TEXT("nor anything done to either with what it showed"), Model->SetOn(OnA, Dirt, true));
		Panel->Refresh();
		TestTrue(TEXT("taken in"), Model->GetSky() == B && Panel->GetTarget().Style == StyleB && Panel->IsEditingEnabled());
		const TSharedPtr<IDetailsView> View = Panel->FindView(TEXT("LensDirt"));
		TestTrue(TEXT("its card edits that sky's style"), View && View->GetSelectedObjects().Num() == 1 && View->GetSelectedObjects()[0] == StyleB);
		TestTrue(TEXT("its switch turns that one's on"), Model->SetOn(Panel->GetTarget(), Dirt, true) && StyleB->LensDirt.bEnabled && !StyleA->LensDirt.bEnabled);

		// The chosen one goes, then comes back.
		GEditor->GetEditorWorldContext().World()->DestroyActor(B);
		TestFalse(TEXT("the sky deleted: nothing can be edited until the panel has taken that in"), Panel->IsEditingEnabled());
		Panel->Refresh();
		TestTrue(TEXT("the other is shown"), Model->GetSky() == A && Panel->GetTarget().Style == StyleA && View->GetSelectedObjects()[0] == StyleA);

		// The style is taken off, renamed, deleted.
		FTestLevel::Use(*A, nullptr);
		TestFalse(TEXT("the style taken off: nothing can be edited until the panel has taken that in"), Panel->IsEditingEnabled());
		Panel->Refresh();
		TestTrue(TEXT("the class defaults are shown, and cannot be edited"), Panel->GetTarget().Lock == ELock::Defaults && !Panel->IsEditingEnabled() && !View->IsPropertyEditingEnabled());
		FTestLevel::Use(*A, StyleA);
		Panel->Refresh();
		TestTrue(TEXT("given back, it can be edited"), Panel->IsEditingEnabled() && View->IsPropertyEditingEnabled());
		const FString OldPath = StyleA->GetPathName();
		StyleA->Rename(TEXT("DS_Renamed"), CreatePackage(*PathOf(TEXT("DS_Renamed"))), REN_DontCreateRedirectors);
		FAssetRegistryModule::AssetRenamed(StyleA, OldPath);
		Panel->Refresh();
		TestTrue(TEXT("renamed, it is still the one"), Panel->GetTarget().Style == StyleA && Panel->IsEditingEnabled());
		const FTarget BeforeDeleting = Panel->GetTarget();
		TestEqual(TEXT("the style deleted"), ObjectTools::ForceDeleteObjects({ StyleA }, false), 1);
		TestFalse(TEXT("nothing can be edited"), Panel->IsEditingEnabled());
		TestFalse(TEXT("nor done with what it showed"), Model->SetOn(BeforeDeleting, Dirt, true));
		Panel->Refresh();
		TestTrue(TEXT("the class defaults are shown"), !A->Style && Panel->GetTarget().Lock == ELock::Defaults && !GetDefault<UDreamSkyStyle>()->LensDirt.bEnabled);

		// Another level: no sky, then one of its own.
		const FTarget OldLevel = Panel->GetTarget();
		FAutomationEditorCommonUtils::CreateNewMap();
		Panel->Refresh();
		TestTrue(TEXT("another level, without a sky"), Panel->GetTarget().Lock == ELock::NoSky && !Panel->FindView(TEXT("LensDirt")) && !(Panel->GetTarget() == OldLevel));
		ADreamSky* C = Scene.AddSky();
		UDreamSkyStyle* StyleC = Scene.AddStyle(TEXT("DS_C"));
		FTestLevel::Use(*C, StyleC);
		Panel->Refresh();
		TestTrue(TEXT("and with one"), Model->GetSky() == C && Panel->GetTarget().Style == StyleC && Panel->IsEditingEnabled());
		const TSharedPtr<IDetailsView> NewView = Panel->FindView(TEXT("LensDirt"));
		TestTrue(TEXT("its card edits that one's style"), NewView && NewView->GetSelectedObjects().Num() == 1 && NewView->GetSelectedObjects()[0] == StyleC);

		// A play session as far as the model is told (a real one is DreamWorld.Tuning.PlayInEditor).
		bool bPlaying = false;
		FModel Told(Scene.Settings.Get(), nullptr, [&bPlaying] { return bPlaying; });
		Told.AllowEditingWhilePlaying();
		bPlaying = true;
		TestTrue(TEXT("playing: locked, and what was allowed before playing does not count"), Told.GetLock() == ELock::Playing && Told.GetStyle() == StyleC
			&& !Told.SetOn(Told.GetTarget(), Dirt, true) && !StyleC->LensDirt.bEnabled);
		TestTrue(TEXT("playing: no copy"), !Told.CopyStyle(Told.GetTarget(), PathOf(TEXT("DS_Playing"))).bOk && !FindPackage(nullptr, *PathOf(TEXT("DS_Playing"))));
		Told.AllowEditingWhilePlaying();
		TestTrue(TEXT("allowed: it can be edited, still not copied"), Told.CanEdit() && Told.SetOn(Told.GetTarget(), Dirt, true) && StyleC->LensDirt.bEnabled
			&& !Told.CopyStyle(Told.GetTarget(), PathOf(TEXT("DS_Playing"))).bOk);
		FTestLevel::Use(*C, nullptr);
		TestTrue(TEXT("allowed: what is read-only anyway stays so"), Told.GetLock() == ELock::Defaults);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningVariablesTest, "DreamWorld.Tuning.Variables", Flags)
	bool FDreamTuningVariablesTest::RunTest(const FString& Parameters)
	{

		// Set from the console, each of them is in the way; restored, it is at its own default (not -1 for all), with nothing
		// left over it.
		int32 Tried = 0;
		for (const FCard& Card : GetCards())
		{
			for (const FVariable& Variable : Card.Variables)
			{
				FPlainVariable Plain(Variable.Name);
				TestFalse(FString::Printf(TEXT("%s: not in the way at first"), Variable.Name), ReadVariable(Variable).bOverrides);
				const TCHAR* Value = Variable.Use == EVariableUse::Allows || Variable.Use == EVariableUse::Scales ? TEXT("0") : TEXT("1");
				Plain.Variable->Set(Value, ECVF_SetByConsole);
				const FVariableState State = ReadVariable(Variable);
				TestTrue(FString::Printf(TEXT("%s: in the way, at %s, set by %s"), Variable.Name, *State.Value, *State.SetBy),
					State.bOverrides && State.SetBy == TEXT("Console") && FCString::Atof(*State.Value) == FCString::Atof(Value));
				const FOutcome Outcome = RestoreVariable(Variable);
				TestTrue(FString::Printf(TEXT("%s: restored (%s)"), Variable.Name, *Outcome.Message.ToString()),
					Outcome.bOk && !ReadVariable(Variable).bOverrides && FCString::Atof(*Plain.Variable->GetString()) == FCString::Atof(*Plain.Variable->GetDefaultValue()) && Plain.SetBy() != ECVF_SetByConsole);
				++Tried;
			}
		}
		AddInfo(FString::Printf(TEXT("%d console variables"), Tried));
		const FVariable& Scale = CardOf(TEXT("LensFlare")).Variables[0];
		const FVariable& Preset = CardOf(TEXT("LensFlare")).Variables[1];
		const FVariable& Splash = CardOf(TEXT("LensSplash")).Variables[0];
		TestTrue(TEXT("the flare's scale: 1 is the style's own; 0, 0.5 and 2 are not"), !Scale.Overrides(1.0f) && Scale.Overrides(0.0f) && Scale.Overrides(0.5f) && Scale.Overrides(2.0f));
		TestTrue(TEXT("the flare's preset: -1 is the style's own; 0 (none) and 2 are not"), !Preset.Overrides(-1.0f) && Preset.Overrides(0.0f) && Preset.Overrides(2.0f));
		TestTrue(TEXT("the splashes: 1 is the style's own; 0 is not"), !Splash.Overrides(1.0f) && Splash.Overrides(0.0f));

		// Something under the console sets it as well: it gets its default all the same, and is told what that was.
		const FVariable& Glare = CardOf(TEXT("LensGlare")).Variables[0];
		{
			FPlainVariable Plain(Glare.Name);
			Plain.Variable->Set(TEXT("0.25"), ECVF_SetByCommandline);
			Plain.Variable->Set(TEXT("0.75"), ECVF_SetByConsole);
			TestEqual(TEXT("the console's is the one in the way"), ReadVariable(Glare).SetBy, FString(TEXT("Console")));
			const FOutcome Outcome = RestoreVariable(Glare);
			const FString Said = Outcome.Message.ToString();
			TestTrue(FString::Printf(TEXT("restored over another: %s"), *Said),
				Outcome.bOk && !ReadVariable(Glare).bOverrides && Plain.Variable->GetFloat() == -1.0f && Said.Contains(TEXT("Commandline")) && Said.Contains(TEXT("0.25")));
		}
		{
			FPlainVariable Plain(Glare.Name);
			Plain.Variable->Set(TEXT("0.25"), ECVF_SetByCode);
			TestEqual(TEXT("nothing from the console: what is in the way is told"), ReadVariable(Glare).SetBy, FString(TEXT("Code")));
			TestTrue(TEXT("and restored"), RestoreVariable(Glare).bOk && Plain.Variable->GetFloat() == -1.0f);
		}
		{
			FPlainVariable Plain(Glare.Name);
			const FOutcome Outcome = RestoreVariable(Glare);
			TestTrue(TEXT("with nothing in the way, nothing is set"), Outcome.bOk && Plain.SetBy() == ECVF_SetByConstructor);
		}

		// What cannot be restored says why, and stays.
		const TCHAR* Name = TEXT("DreamWorldPanelTest.ReadOnly");
		IConsoleVariable* ReadOnly = IConsoleManager::Get().RegisterConsoleVariable(Name, -1.0f, TEXT("The Dream World Panel's test."), ECVF_ReadOnly);
		if (TestNotNull(TEXT("a read-only variable"), ReadOnly))
		{
			ReadOnly->Set(TEXT("0.5"), ECVF_SetByConsoleVariablesIni);
			FVariable Locked;
			Locked.Name = Name;
			const FOutcome Outcome = RestoreVariable(Locked);
			const FString Said = Outcome.Message.ToString();
			TestTrue(FString::Printf(TEXT("not restored: %s"), *Said), !Outcome.bOk && ReadOnly->GetFloat() == 0.5f && Said.Contains(Name) && Said.Contains(ReadVariable(Locked).SetBy));
			IConsoleManager::Get().UnregisterConsoleObject(Name, false);
		}
		// (Its default is in the way itself: nothing it can be put back to.)
		const TCHAR* StuckName = TEXT("DreamWorldPanelTest.Stuck");
		if (TestNotNull(TEXT("a variable in the way at its default"), IConsoleManager::Get().RegisterConsoleVariable(StuckName, 1.0f, TEXT("The Dream World Panel's test."), ECVF_Default)))
		{
			FVariable Stuck;
			Stuck.Name = StuckName;
			const FOutcome Outcome = RestoreVariable(Stuck);
			TestTrue(FString::Printf(TEXT("not restored either: %s"), *Outcome.Message.ToString()), !Outcome.bOk && Outcome.Message.ToString().Contains(StuckName));
			IConsoleManager::Get().UnregisterConsoleObject(StuckName, false);
		}
		FVariable Missing;
		Missing.Name = TEXT("DreamWorldPanelTest.Missing");
		TestTrue(TEXT("nor is one that is not there"), !ReadVariable(Missing).bOverrides && !RestoreVariable(Missing).bOk);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningViewTest, "DreamWorld.Tuning.View", Flags)
	bool FDreamTuningViewTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene;
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_View"));
		FTestLevel::Use(*Sky, Style);
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		auto CountShown = [&Panel]
		{
			int32 Count = 0;
			for (const FCard& Card : GetCards())
			{
				Count += Panel->GetShown(Card.Member).Num();
			}
			return Count;
		};

		// The lens page: a card an effect, all of its settings in it and no others, the common ones first.
		TestTrue(TEXT("it opens on the lens"), Panel->GetCategory() == ECategory::Lens && !Panel->GetFilter().IsActive());
		for (const FCard& Card : GetCards())
		{
			const TSharedPtr<IDetailsView> View = Panel->FindView(Card.Member);
			if (!TestTrue(FString::Printf(TEXT("%s has its card"), *Card.Member.ToString()), View.IsValid()))
			{
				continue;
			}
			TArray<FName> All = Card.Common;
			All.Append(Card.Advanced);
			TestTrue(FString::Printf(TEXT("%s: the card has all its settings"), *Card.Member.ToString()), Panel->GetShown(Card.Member) == All);
			TArray<FName> Rows = Displayed(*View, Card.Member);
			Rows.SetNum(FMath::Min(Rows.Num(), Card.Common.Num()));
			TestTrue(FString::Printf(TEXT("%s: its rows begin with the common settings (%s)"), *Card.Member.ToString(), *Join(Displayed(*View, Card.Member))), Rows == Card.Common);
			const bool bOwn = !View->GetPropertiesInOrderDisplayed().ContainsByPredicate([&Card](const FPropertyPath& Path)
			{
				return Path.IsValid() && Path.GetRootProperty().Property.IsValid() && Path.GetRootProperty().Property->GetFName() != Card.Member;
			});
			TestTrue(FString::Printf(TEXT("%s: no other effect's rows"), *Card.Member.ToString()), bOwn);
			TestTrue(FString::Printf(TEXT("%s: it can be edited"), *Card.Member.ToString()), View->IsPropertyEditingEnabled());
		}

		// The other categories have no cards: nothing in them that does nothing.
		for (int32 Index = 0; Index < int32(ECategory::Count); ++Index)
		{
			if (ECategory(Index) != ECategory::Lens)
			{
				Panel->ShowCategory(ECategory(Index));
				TestEqual(FString::Printf(TEXT("category %d shows no setting"), Index), CountShown(), 0);
				TestFalse(FString::Printf(TEXT("category %d shows no card"), Index), Panel->FindView(TEXT("LensFlare")).IsValid());
			}
		}

		// Searching, in every category: names of settings and of cards, every word; what is not connected is not found.
		auto Search = [&Panel](const TCHAR* Text)
		{
			FFilter Filter;
			Filter.Search = Text;
			Panel->SetFilter(Filter);
		};
		Search(TEXT("halo"));
		TestTrue(TEXT("halo: the flare's two"), CountShown() == 2 && Join(Panel->GetShown(TEXT("LensFlare"))) == TEXT("Halo HaloRadius"));
		if (const TSharedPtr<IDetailsView> View = Panel->FindView(TEXT("LensFlare")); TestTrue(TEXT("halo: the flare's card"), View.IsValid()))
		{
			TestEqual(TEXT("halo: their rows, not hidden under Advanced"), Join(Displayed(*View, TEXT("LensFlare"))), FString(TEXT("Halo HaloRadius")));
		}
		Search(TEXT("  lens   FLARE "));
		TestEqual(TEXT("lens flare: all of its card"), Panel->GetShown(TEXT("LensFlare")).Num(), 8);
		Search(TEXT("flare halo radius"));
		TestTrue(TEXT("every word has to be found"), CountShown() == 1 && Join(Panel->GetShown(TEXT("LensFlare"))) == TEXT("HaloRadius"));
		Search(TEXT("rainbow"));
		TestEqual(TEXT("rainbow is not connected"), CountShown(), 0);
		Search(TEXT("   "));
		TestTrue(TEXT("nothing to search: the category again"), !Panel->GetFilter().IsActive() && CountShown() == 0);

		// A category picked while searching ends the search: it is shown, not more results.
		Search(TEXT("halo"));
		Panel->ShowCategory(ECategory::Clouds);
		TestTrue(TEXT("searching, then a category that is not connected: it, and no results"), Panel->GetCategory() == ECategory::Clouds
			&& !Panel->GetFilter().IsActive() && Panel->GetFilter().Search.IsEmpty() && CountShown() == 0);
		Search(TEXT("halo"));
		Panel->ShowCategory(ECategory::Lens);
		TestEqual(TEXT("searching, then the lens: all of its settings"), Panel->GetShown(TEXT("LensFlare")).Num(), 8);

		// Favourites: kept by the test's settings alone.
		Model->SetFavourite(TEXT("LensDirt.Scale"), true);
		Model->SetFavourite(TEXT("ScreenFrost.Blur"), true);
		Model->SetFavourite(TEXT("ScreenFrost.Blur"), true);
		FFilter Filter;
		Filter.bFavourites = true;
		Panel->SetFilter(Filter);
		TestTrue(TEXT("the two with a star"), CountShown() == 2 && Panel->GetShown(TEXT("LensDirt")).Contains(FName(TEXT("Scale"))) && Panel->GetShown(TEXT("ScreenFrost")).Contains(FName(TEXT("Blur"))));
		Model->SetFavourite(TEXT("ScreenFrost.Blur"), false);
		Panel->SetFilter(Filter);
		TestTrue(TEXT("one left"), CountShown() == 1 && FString::Join(Scene.Settings->Favourites, TEXT(" ")) == TEXT("LensDirt.Scale"));
		TestTrue(TEXT("the user's own stars have not changed"), GetDefault<UDreamTuningSettings>()->Favourites == Scene.UsersFavourites);

		// Modified only, alone and with a search.
		Filter = FFilter();
		Filter.bModified = true;
		Panel->SetFilter(Filter);
		TestEqual(TEXT("nothing is modified"), CountShown(), 0);
		TestTrue(TEXT("two are"), Model->SetOn(Model->GetTarget(), CardOf(TEXT("LensLeak")), true) && Model->SetOn(Model->GetTarget(), CardOf(TEXT("LensFlare")), true));
		Panel->SetFilter(Filter);
		TestTrue(TEXT("and shown"), CountShown() == 2 && Panel->GetShown(TEXT("LensLeak")).Contains(FName(TEXT("bEnabled"))) && Panel->GetShown(TEXT("LensFlare")).Contains(FName(TEXT("Preset"))));
		Filter.Search = TEXT("leak");
		Panel->SetFilter(Filter);
		TestEqual(TEXT("one with the search"), CountShown(), 1);
		Filter.Search.Reset();
		Panel->SetFilter(Filter);
		GEditor->UndoTransaction();
		TestEqual(TEXT("undoing one takes it off the list"), CountShown(), 1);

		// A style that is read-only is shown whole, and cannot be edited in any of its cards.
		Panel->SetFilter(FFilter());
		Panel->ShowCategory(ECategory::Lens);
		FTestLevel::Use(*Sky, nullptr);
		Panel->Refresh();
		for (const FCard& Card : GetCards())
		{
			const TSharedPtr<IDetailsView> View = Panel->FindView(Card.Member);
			TestTrue(FString::Printf(TEXT("%s: shown, and read-only"), *Card.Member.ToString()),
				View && !Panel->GetShown(Card.Member).IsEmpty() && !Displayed(*View, Card.Member).IsEmpty() && !View->IsPropertyEditingEnabled());
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningPlayTest, "DreamWorld.Tuning.PlayInEditor", Flags)
	bool FDreamTuningPlayTest::RunTest(const FString& Parameters)
	{
		struct FState
		{
			TUniquePtr<FTestLevel> Scene = MakeUnique<FTestLevel>();
			UWorld* World = nullptr;
			ADreamSky* Sky = nullptr;
			UDreamSkyStyle* Style = nullptr;
			TSharedPtr<SDreamTuningPanel> Panel;
			double Started = 0.0;
		};
		const TSharedRef<FState> State = MakeShared<FState>();
		State->World = State->Scene->World;
		State->Sky = State->Scene->AddSky();
		State->Style = State->Scene->AddStyle(TEXT("DS_Play"));
		FTestLevel::Use(*State->Sky, State->Style);
		State->Panel = SNew(SDreamTuningPanel).Model(MakeShared<FModel>(State->Scene->Settings.Get()));
		TestTrue(TEXT("before playing it can be edited"), State->Panel->IsEditingEnabled());

		auto Then = [](TFunction<void()> Step)
		{
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Step] { Step(); return true; }));
		};
		auto WaitFor = [this, State](const TCHAR* What, TFunction<bool()> Condition)
		{
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, What, Condition]
			{
				State->Started = State->Started > 0.0 ? State->Started : FPlatformTime::Seconds();
				const bool bMet = Condition();
				if (!bMet && FPlatformTime::Seconds() - State->Started < 60.0)
				{
					return false;
				}
				TestTrue(What, bMet);
				State->Started = 0.0;
				return true;
			}));
		};
		// Twice: what was allowed in the first session is not in the second.
		for (int32 Session = 0; Session < 2; ++Session)
		{
			Then([]
			{
				FRequestPlaySessionParams Params;
				Params.WorldType = EPlaySessionWorldType::PlayInEditor;
				GEditor->RequestPlaySession(Params);
			});
			WaitFor(TEXT("playing"), [] { return GEditor->PlayWorld != nullptr; });
			Then([this, State]
			{
				if (!GEditor->PlayWorld)
				{
					return;
				}
				const FCard& Dirt = CardOf(TEXT("LensDirt"));
				FModel& Model = State->Panel->GetModel();
				TestFalse(TEXT("playing: nothing can be edited, whether or not the panel has taken that in"), State->Panel->IsEditingEnabled());
				State->Panel->Refresh();
				const TSharedPtr<IDetailsView> View = State->Panel->FindView(TEXT("LensDirt"));
				TestTrue(TEXT("playing: it stays on the level being edited and its sky, locked"), Model.GetWorld() == State->World && Model.GetSky() == State->Sky
					&& State->Panel->GetTarget().Lock == ELock::Playing && !State->Panel->IsEditingEnabled() && View && !View->IsPropertyEditingEnabled());
				ADreamSky* Played = GEditor->PlayWorld->GetSubsystem<UDreamSkySubsystem>() ? GEditor->PlayWorld->GetSubsystem<UDreamSkySubsystem>()->GetSky() : nullptr;
				TestTrue(TEXT("playing: the sky being played is another"), Played && Played != State->Sky);
				Model.ChooseSky(Played);
				TestTrue(TEXT("playing: and cannot be chosen"), Model.GetSky() == State->Sky);
				const bool bWas = State->Style->LensDirt.bEnabled;
				TestTrue(TEXT("playing: the switches do nothing"), !Model.SetOn(Model.GetTarget(), Dirt, !bWas) && State->Style->LensDirt.bEnabled == bWas);
				TestTrue(TEXT("playing: no copy"), !Model.CopyStyle(Model.GetTarget(), PathOf(TEXT("DS_Playing"))).bOk && State->Sky->Style == State->Style);
				Model.AllowEditingWhilePlaying();
				State->Panel->Refresh();
				TestTrue(TEXT("playing, allowed: the style can be edited"), State->Panel->IsEditingEnabled() && View && View->IsPropertyEditingEnabled()
					&& Model.SetOn(State->Panel->GetTarget(), Dirt, !bWas) && State->Style->LensDirt.bEnabled != bWas);
				TestTrue(TEXT("playing, allowed: neither sky has another style"), State->Sky->Style == State->Style && Played && Played->Style == State->Style);
			});
			ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
			WaitFor(TEXT("stopped"), [] { return !GEditor->PlayWorld && !GEditor->IsPlaySessionInProgress(); });
			Then([this, State]
			{
				State->Panel->Refresh();
				TestTrue(TEXT("stopped: the same level, sky and style, not locked"), State->Panel->GetModel().GetWorld() == State->World
					&& State->Panel->GetTarget().Sky == State->Sky && State->Panel->GetTarget().Style == State->Style && State->Panel->IsEditingEnabled());
			});
		}
		Then([this, State]
		{
			TestFalse(TEXT("turned on in one session and off in the other, both kept"), State->Style->LensDirt.bEnabled);
			State->Panel.Reset();
			State->Scene.Reset();
		});
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
