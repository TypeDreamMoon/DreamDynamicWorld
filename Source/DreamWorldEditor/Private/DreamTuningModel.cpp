// Copyright DreamMoon. All Rights Reserved.

#include "DreamTuningModel.h"
#include "DreamTuningSettings.h"
#include "DreamWorldEditorUI.h"
#include "DreamSky.h"
#include "DreamSkySubsystem.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Engine/DeveloperSettings.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Text.h"
#include "Misc/PackageName.h"
#include "Misc/TransactionObjectEvent.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

namespace DreamWorld::Tuning::ModelImpl
{
	static const TCHAR* const PluginRoot = TEXT("/DreamDynamicWorld/");
	static const TCHAR* const ProjectRoot = TEXT("/Game/");
	static const FName FlarePreset(TEXT("Preset"));

	/** A part's setting: the members from its owner that lead to it (null when there is no such thing). */
	struct FSetting
	{
		TArray<FProperty*> Chain;
		FProperty* Property = nullptr;

		FSetting(const FPart& Part, FName Name)
		{
			const UClass* Owner = Part.OwnerClass();
			Property = Owner ? FindByPath(Owner, Part.PathOf(Name), &Chain) : nullptr;
		}

		explicit operator bool() const { return Property != nullptr; }

		const void* In(const UObject& Owner) const
		{
			return Property->ContainerPtrToValuePtr<void>(Container(Owner));
		}

		/** The struct (or the owner) the setting is in. */
		const void* Container(const UObject& Owner) const
		{
			const void* Value = &Owner;
			for (int32 Index = 0; Index < Chain.Num() - 1; ++Index)
			{
				Value = Chain[Index]->ContainerPtrToValuePtr<void>(Value);
			}
			return Value;
		}
	};

	/** Changes a setting as a property row does, so undo, the owner's listeners and the skies showing it all hear of it. */
	static void Change(UObject& Owner, const FSetting& Setting, TFunctionRef<void()> Write)
	{
		FEditPropertyChain Chain;
		for (FProperty* Member : Setting.Chain)
		{
			Chain.AddTail(Member);
		}
		Chain.SetActiveMemberPropertyNode(Setting.Chain[0]);
		Chain.SetActivePropertyNode(Setting.Property);
		Owner.Modify();
		Owner.PreEditChange(Chain);
		Write();
		FPropertyChangedEvent Event(Setting.Property, EPropertyChangeType::ValueSet);
		Event.SetActiveMemberProperty(Setting.Chain[0]);
		FPropertyChangedChainEvent ChainEvent(Chain, Event);
		Owner.PostEditChangeChainProperty(ChainEvent);
	}

	/** Where the panel remembers whether a card shows its overrides. */
	static FString OverridesKey(const FCard& Card)
	{
		return Card.Member.ToString();
	}

	static IConsoleVariable* FindVariable(const FVariable& Variable)
	{
		return IConsoleManager::Get().FindConsoleVariable(Variable.Name);
	}

	static EConsoleVariableFlags SetBy(const IConsoleVariable& Variable)
	{
		return EConsoleVariableFlags(uint32(Variable.GetFlags()) & uint32(ECVF_SetByMask));
	}

	/** The text as it is in the source (English), whatever the editor's language. */
	static FString SourceOf(const FText& Text)
	{
		const FString* Source = FTextInspector::GetSourceString(Text);
		return Source ? *Source : Text.ToString();
	}
}

FText DreamWorld::Tuning::LockReason(ELock Lock)
{
	switch (Lock)
	{
	case ELock::NoSky: return LOCTEXT("LockNoSky", "There is no Dream Sky in this level.");
	case ELock::Defaults: return LOCTEXT("LockDefaults", "This sky has no style of its own and uses the plugin's default one, which is read-only. Copy it to change it.");
	case ELock::Plugin: return LOCTEXT("LockPlugin", "This style comes with the plugin and is read-only. Copy it to change it.");
	case ELock::NotAnAsset: return LOCTEXT("LockNotAnAsset", "This style is not a saved asset, so changes to it would be lost. Copy it to change it.");
	case ELock::Playing: return LOCTEXT("LockPlaying", "The settings are locked while the level is being played.");
	default: return FText::GetEmpty();
	}
}

FText DreamWorld::Tuning::FlareSwitchName()
{
	return LOCTEXT("FlareSwitch", "Enabled");
}

DreamWorld::Tuning::FVariableState DreamWorld::Tuning::ReadVariable(const FVariable& Variable)
{
	using namespace ModelImpl;
	FVariableState State;
	if (const IConsoleVariable* Found = FindVariable(Variable))
	{
		State.Value = Found->GetString();
		State.SetBy = GetConsoleVariableSetByName(SetBy(*Found));
		State.bOverrides = Variable.Overrides(Found->GetFloat());
	}
	return State;
}

DreamWorld::Tuning::FOutcome DreamWorld::Tuning::RestoreVariable(const FVariable& Variable)
{
	using namespace ModelImpl;
	const FText Name = FText::FromString(Variable.Name);
	IConsoleVariable* Found = FindVariable(Variable);
	if (!Found)
	{
		return { false, FText::Format(LOCTEXT("RestoreMissing", "There is no console variable {0}."), Name) };
	}
	if (!ReadVariable(Variable).bOverrides)
	{
		return { true, FText::Format(LOCTEXT("RestoreNothing", "{0} changes nothing already."), Name) };
	}
	if (Found->TestFlags(ECVF_ReadOnly))
	{
		return { false, FText::Format(LOCTEXT("RestoreReadOnly", "{0} could not be restored: it is read-only (set by {1})."), Name, FText::FromString(ReadVariable(Variable).SetBy)) };
	}
	if (SetBy(*Found) == ECVF_SetByConsole)
	{
		Found->Unset(ECVF_SetByConsole);
	}
	FVariableState Left = ReadVariable(Variable);
	if (!Left.bOverrides)
	{
		return { true, FText::Format(LOCTEXT("Restored", "{0} is back at {1}."), Name, FText::FromString(Left.Value)) };
	}
	// Something under the console sets it as well: the default goes over it.
	Found->Set(*Found->GetDefaultValue(), ECVF_SetByConsole);
	const FVariableState Now = ReadVariable(Variable);
	if (!Now.bOverrides)
	{
		return { true, FText::Format(LOCTEXT("RestoredOver", "{0} is at its default, {1}, for this session. {2} also sets it (to {3}), so that can come back the next time the editor starts."),
			Name, FText::FromString(Now.Value), FText::FromString(Left.SetBy), FText::FromString(Left.Value)) };
	}
	return { false, FText::Format(LOCTEXT("RestoreFailed", "{0} could not be restored: it is still {1}, set by {2}."), Name, FText::FromString(Now.Value), FText::FromString(Now.SetBy)) };
}

namespace DreamWorld::Tuning
{
	FModel::FModel(UDreamTuningSettings* InSettings, TFunction<UWorld*()> InWorld, TFunction<bool()> InIsPlaying)
		: Settings(InSettings)
		, World(MoveTemp(InWorld))
		, Playing(MoveTemp(InIsPlaying))
	{
		check(Settings);
		SaveSettings = [](UObject& Object)
		{
			// (As the project settings' own page does with settings kept in the project's defaults.)
			if (Object.GetClass()->HasAnyClassFlags(CLASS_DefaultConfig))
			{
				Object.TryUpdateDefaultConfigFile();
			}
			else
			{
				Object.SaveConfig();
			}
		};
		if (GEditor)
		{
			GEditor->RegisterForUndo(this);
		}
		PreChangeHandle = FCoreUObjectDelegates::OnPreObjectPropertyChanged.AddRaw(this, &FModel::HandlePreChange);
		RenamedHandle = IAssetRegistry::GetChecked().OnAssetRenamed().AddRaw(this, &FModel::HandleAssetRenamed);
		RemovedHandle = IAssetRegistry::GetChecked().OnAssetRemoved().AddRaw(this, &FModel::HandleAssetRemoved);
		PlayBeginHandle = FEditorDelegates::PreBeginPIE.AddRaw(this, &FModel::HandlePlay);
		PlayEndHandle = FEditorDelegates::EndPIE.AddRaw(this, &FModel::HandlePlay);
	}

	FModel::~FModel()
	{
		FEditorDelegates::EndPIE.Remove(PlayEndHandle);
		FEditorDelegates::PreBeginPIE.Remove(PlayBeginHandle);
		if (IAssetRegistry* Registry = IAssetRegistry::Get())
		{
			Registry->OnAssetRenamed().Remove(RenamedHandle);
			Registry->OnAssetRemoved().Remove(RemovedHandle);
		}
		FCoreUObjectDelegates::OnPreObjectPropertyChanged.Remove(PreChangeHandle);
		if (GEditor)
		{
			GEditor->UnregisterForUndo(this);
		}
	}

	UDreamSkyStyle* FModel::SourceStyle(const ADreamSky* Sky)
	{
		if (!Sky)
		{
			return nullptr;
		}
		return IsValid(Sky->Style) ? Sky->Style.Get() : UDreamSkySubsystem::GetDefaultStyle();
	}

	ELock FModel::LockOf(const UDreamSkyStyle* Style)
	{
		if (!Style)
		{
			return ELock::NoSky;
		}
		if (Style->IsTemplate())
		{
			return ELock::Defaults;
		}
		if (Style->GetPackage()->GetName().StartsWith(ModelImpl::PluginRoot))
		{
			return ELock::Plugin;
		}
		return Style->IsAsset() ? ELock::None : ELock::NotAnAsset;
	}

	UWorld* FModel::GetWorld() const
	{
		return World ? World() : EditorUI::EditedWorld();
	}

	TArray<ADreamSky*> FModel::GetSkies() const
	{
		TArray<ADreamSky*> Skies;
		if (UWorld* Edited = GetWorld())
		{
			for (TActorIterator<ADreamSky> It(Edited); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed())
				{
					Skies.Add(*It);
				}
			}
		}
		return Skies;
	}

	ADreamSky* FModel::GetSkyInCharge() const
	{
		const UWorld* Edited = GetWorld();
		const UDreamSkySubsystem* Subsystem = Edited ? Edited->GetSubsystem<UDreamSkySubsystem>() : nullptr;
		return Subsystem ? Subsystem->GetSky() : nullptr;
	}

	ADreamSky* FModel::GetSky() const
	{
		const TArray<ADreamSky*> Skies = GetSkies();
		if (ADreamSky* Sky = Chosen.Get(); Sky && Skies.Contains(Sky))
		{
			return Sky;
		}
		if (ADreamSky* Sky = GetSkyInCharge(); Sky && Skies.Contains(Sky))
		{
			return Sky;
		}
		return Skies.IsEmpty() ? nullptr : Skies[0];
	}

	void FModel::ChooseSky(ADreamSky* Sky)
	{
		Chosen = Sky;
	}

	ELock FModel::GetLock() const
	{
		return GetTarget().Lock;
	}

	FTarget FModel::GetTarget() const
	{
		ADreamSky* Sky = GetSky();
		UDreamSkyStyle* Style = SourceStyle(Sky);
		FTarget Target;
		Target.World = GetWorld();
		Target.Sky = Sky;
		Target.Style = Style;
		Target.Lock = LockOf(Style);
		Target.bPlaying = IsPlaying() && !bEditWhilePlaying;
		if (Target.Lock == ELock::None && Target.bPlaying)
		{
			Target.Lock = ELock::Playing;
		}
		return Target;
	}

	UObject* FModel::GetOwner(const FPart& Part) const
	{
		ADreamSky* Sky = GetSky();
		if (!Sky)
		{
			return nullptr;
		}
		switch (Part.Layer)
		{
		case ELayer::Style: return SourceStyle(Sky);
		case ELayer::Level:
			if (Part.Actor.IsEmpty())
			{
				return Sky;
			}
			if (const UClass* Class = Part.OwnerClass(); Class && Class->IsChildOf<AActor>() && Sky->GetWorld())
			{
				// The level's first one (the others of it are edited on their own, in the Details panel).
				TActorIterator<AActor> It(Sky->GetWorld(), const_cast<UClass*>(Class));
				return It ? *It : nullptr;
			}
			return nullptr;
		case ELayer::Project:
			if (const UClass* Class = Part.OwnerClass())
			{
				return Class->GetDefaultObject();
			}
			return nullptr;
		default: return nullptr;
		}
	}

	bool FModel::CanEdit(const FTarget& Target, const FPart& Part)
	{
		if (Part.Layer == ELayer::Style)
		{
			return Target.Lock == ELock::None;
		}
		return Target.Sky.IsValid() && !Target.bPlaying;
	}

	bool FModel::CanEdit(const FPart& Part) const
	{
		return CanEdit(GetTarget(), Part) && GetOwner(Part) != nullptr;
	}

	TOptional<EDreamSkyCloudLook> FModel::GetShownCloudLook() const
	{
		const ADreamSky* Sky = GetSky();
		return Sky ? Sky->GetEffectiveCloudLook() : TOptional<EDreamSkyCloudLook>();
	}

	TOptional<EDreamSkyCloudLook> FModel::GetCloudLook() const
	{
		const ADreamSky* Sky = GetSky();
		return Sky ? Sky->CloudLook : TOptional<EDreamSkyCloudLook>();
	}

	bool FModel::SetCloudLook(const FTarget& On, EDreamSkyCloudLook Look)
	{
		ADreamSky* Sky = GetSky();
		FPart Part;
		Part.Layer = ELayer::Level;
		if (!Sky || !(On == GetTarget()) || !CanEdit(On, Part))
		{
			return false;
		}
		if (Sky->CloudLook == Look)
		{
			return true;
		}
		const FScopedTransaction Transaction(LOCTEXT("SetCloudLook", "Change the Cloud Look"));
		const ModelImpl::FSetting Setting(Part, GET_MEMBER_NAME_CHECKED(ADreamSky, CloudLook));
		ModelImpl::Change(*Sky, Setting, [Sky, Look] { Sky->CloudLook = Look; });
		return true;
	}

	bool FModel::IsLookShown(const FPart& Part) const
	{
		return !Part.Look.IsSet() || GetShownCloudLook() == Part.Look;
	}

	bool FModel::AreOverridesShown(const FCard& Card) const
	{
		return Settings->ShownOverrides.Contains(ModelImpl::OverridesKey(Card));
	}

	void FModel::SetOverridesShown(const FCard& Card, bool bShown)
	{
		if (bShown == AreOverridesShown(Card))
		{
			return;
		}
		if (bShown)
		{
			Settings->ShownOverrides.Add(ModelImpl::OverridesKey(Card));
		}
		else
		{
			Settings->ShownOverrides.Remove(ModelImpl::OverridesKey(Card));
		}
		Settings->Save();
	}

	int32 FModel::CountOverrides(const FCard& Card) const
	{
		const ADreamSky* Sky = GetSky();
		int32 Count = 0;
		for (const FPart& Part : Card.Parts)
		{
			if (!Sky || !Part.bOverrides || !IsLookShown(Part))
			{
				continue;
			}
			for (const FName& Name : Part.All())
			{
				const ModelImpl::FSetting Setting(Part, Name);
				const FBoolProperty* Switch = Setting ? FindOverrideSwitch(*Setting.Property) : nullptr;
				if (Switch)
				{
					// (The switch is in the same struct as the value.)
					Count += Switch->GetPropertyValue_InContainer(Setting.Container(*Sky)) ? 1 : 0;
				}
			}
		}
		return Count;
	}

	bool FModel::IsPlaying() const
	{
		return Playing ? Playing() : GEditor && (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress());
	}

	void FModel::AllowEditingWhilePlaying()
	{
		bEditWhilePlaying = IsPlaying();
	}

	TOptional<bool> FModel::IsOn(const FCard& Card) const
	{
		const UDreamSkyStyle* Style = GetStyle();
		if (!Style || Card.Parts.IsEmpty())
		{
			return {};
		}
		if (Card.Switch.IsNone())
		{
			if (Card.Member == FName(TEXT("LensFlare")))
			{
				return Style->LensFlare.Preset != EDreamSkyLensFlarePreset::None;
			}
			return {};
		}
		const UObject* Owner = GetOwner(Card.Parts[0]);
		const ModelImpl::FSetting Switch(Card.Parts[0], Card.Switch);
		const FBoolProperty* Bool = CastField<FBoolProperty>(Switch.Property);
		return Bool && Owner ? Bool->GetPropertyValue(Switch.In(*Owner)) : TOptional<bool>();
	}

	bool FModel::SetOn(const FTarget& On, const FCard& Card, bool bOn)
	{
		using namespace ModelImpl;
		UDreamSkyStyle* Style = GetStyle();
		const TOptional<bool> Was = IsOn(Card);
		if (!Style || !Was.IsSet() || !CanEdit(On, Card.Parts[0]) || !(On == GetTarget()))
		{
			return false;
		}
		if (Was.GetValue() == bOn)
		{
			return true;
		}
		UObject* Owner = GetOwner(Card.Parts[0]);
		const FSetting Switch(Card.Parts[0], Card.Switch.IsNone() ? FlarePreset : Card.Switch);
		if (!Switch || !Owner)
		{
			return false;
		}
		const FScopedTransaction Transaction(FText::Format(bOn ? LOCTEXT("TurnOn", "Turn On {0}") : LOCTEXT("TurnOff", "Turn Off {0}"), Card.Title));
		if (Card.Switch.IsNone())
		{
			// (Taken before the change, which is heard of and notes the preset it had.)
			const EDreamSkyLensFlarePreset Preset = bOn ? GetFlarePresetToTurnOn(*Style) : EDreamSkyLensFlarePreset::None;
			Change(*Style, Switch, [Style, Preset] { Style->LensFlare.Preset = Preset; });
		}
		else
		{
			Change(*Owner, Switch, [Owner, &Switch, bOn]
			{
				CastFieldChecked<FBoolProperty>(Switch.Property)->SetPropertyValue(const_cast<void*>(Switch.In(*Owner)), bOn);
			});
			if (Card.Parts[0].Layer == ELayer::Project)
			{
				SaveSettings(*Owner);
			}
		}
		return true;
	}

	EDreamSkyLensFlarePreset FModel::GetFlarePresetToTurnOn(const UDreamSkyStyle& Style) const
	{
		const EDreamSkyLensFlarePreset* Last = Settings->FlarePresets.Find(Style.GetPathName());
		// (The settings file is text anyone can edit.)
		const bool bUsable = Last && *Last > EDreamSkyLensFlarePreset::None && *Last <= EDreamSkyLensFlarePreset::Stylized;
		return bUsable ? *Last : EDreamSkyLensFlarePreset::Natural;
	}

	void FModel::NoteFlarePreset()
	{
		const UDreamSkyStyle* Style = GetStyle();
		if (!Style || LockOf(Style) != ELock::None || Style->LensFlare.Preset == EDreamSkyLensFlarePreset::None)
		{
			return;
		}
		EDreamSkyLensFlarePreset& Last = Settings->FlarePresets.FindOrAdd(Style->GetPathName(), EDreamSkyLensFlarePreset::None);
		if (Last != Style->LensFlare.Preset)
		{
			Last = Style->LensFlare.Preset;
			Settings->Save();
		}
	}

	void FModel::HandlePreChange(UObject* Object, const FEditPropertyChain& Chain)
	{
		if (Object && Object->IsA<UDreamSkyStyle>() && Object == GetStyle())
		{
			NoteFlarePreset();
		}
	}

	void FModel::HandleAssetRenamed(const FAssetData& Asset, const FString& OldPath)
	{
		EDreamSkyLensFlarePreset Last;
		if (Settings->FlarePresets.RemoveAndCopyValue(OldPath, Last))
		{
			Settings->FlarePresets.Add(Asset.GetObjectPathString(), Last);
			Settings->Save();
		}
	}

	void FModel::HandleAssetRemoved(const FAssetData& Asset)
	{
		// (A style that is gone keeps nothing in its user's settings: they would only fill up with paths of no asset.)
		if (Settings->FlarePresets.Remove(Asset.GetObjectPathString()) > 0)
		{
			Settings->Save();
		}
	}

	bool FModel::IsModified(const UDreamSkyStyle& Style, const FCard& Card, FName Property)
	{
		if (Card.Parts.IsEmpty() || Card.Parts[0].Layer != ELayer::Style)
		{
			return false;
		}
		const ModelImpl::FSetting Setting(Card.Parts[0], Property);
		const UDreamSkyStyle* Defaults = Cast<UDreamSkyStyle>(Style.GetArchetype());
		return Setting && Defaults && !Setting.Property->Identical(Setting.In(Style), Setting.In(*Defaults), PPF_None);
	}

	bool FModel::IsModified(const FPart& Part, FName Property) const
	{
		const UObject* Owner = Part.Layer == ELayer::Project ? nullptr : GetOwner(Part);
		const UObject* Defaults = Owner ? Owner->GetArchetype() : nullptr;
		const ModelImpl::FSetting Setting(Part, Property);
		return Setting && Defaults && Defaults != Owner && !Setting.Property->Identical(Setting.In(*Owner), Setting.In(*Defaults), PPF_None);
	}

	bool FModel::IsFavourite(const FString& Path) const
	{
		return Settings->Favourites.Contains(Path);
	}

	void FModel::SetFavourite(const FString& Path, bool bFavourite)
	{
		if (bFavourite == IsFavourite(Path))
		{
			return;
		}
		if (bFavourite)
		{
			Settings->Favourites.Add(Path);
		}
		else
		{
			Settings->Favourites.Remove(Path);
		}
		Settings->Save();
	}

	bool FModel::IsCollapsed(const FCard& Card) const
	{
		return Settings->CollapsedCards.Contains(Card.Member.ToString());
	}

	void FModel::SetCollapsed(const FCard& Card, bool bCollapsed)
	{
		if (bCollapsed == IsCollapsed(Card))
		{
			return;
		}
		if (bCollapsed)
		{
			Settings->CollapsedCards.Add(Card.Member.ToString());
		}
		else
		{
			Settings->CollapsedCards.Remove(Card.Member.ToString());
		}
		Settings->Save();
	}

	TArray<FName> FModel::GetShown(const FCard& Card, const FFilter& Filter, int32 PartIndex) const
	{
		using namespace ModelImpl;
		TArray<FName> Shown;
		if (!Card.Parts.IsValidIndex(PartIndex))
		{
			return Shown;
		}
		const FPart& Part = Card.Parts[PartIndex];
		if (!GetStyle() || !GetOwner(Part) || !IsLookShown(Part) || (Part.bOverrides && !AreOverridesShown(Card)))
		{
			return Shown;
		}
		TArray<FString> Words;
		Filter.Search.ParseIntoArrayWS(Words);
		const FString Title = Card.Title.ToString() + TEXT("\n") + SourceOf(Card.Title);

		TArray<FName> All = Part.Common;
		All.Append(Part.Advanced);
		// (Not sorted, or the advanced ones by being on neither list.)
		All.Append(FindUnsorted(Part));
		for (const FName& Name : All)
		{
			const FSetting Setting(Part, Name);
			if (!Setting || (Filter.bFavourites && !IsFavourite(Part.KeyOf(Name))) || (Filter.bModified && !IsModified(Part, Name)))
			{
				continue;
			}
			const FText DisplayName = Setting.Property->GetDisplayNameText();
			FString Text = Title + TEXT("\n") + DisplayName.ToString() + TEXT("\n") + SourceOf(DisplayName) + TEXT("\n") + Name.ToString();
			if (Card.Member == FName(TEXT("LensFlare")) && Name == FlarePreset)
			{
				// The row that turns the flare on is this one's.
				Text += TEXT("\n") + FlareSwitchName().ToString() + TEXT("\n") + SourceOf(FlareSwitchName());
			}
			if (Words.ContainsByPredicate([&Text](const FString& Word) { return !Text.Contains(Word); }))
			{
				continue;
			}
			Shown.Add(Name);
		}
		return Shown;
	}

	FString FModel::SuggestCopyName() const
	{
		const UWorld* Edited = GetWorld();
		FString Name = TEXT("DS_") + (Edited ? FPackageName::GetShortName(Edited->GetPackage()) : FString(TEXT("DreamSky")));
		for (TCHAR& Character : Name)
		{
			if (!FChar::IsAlnum(Character))
			{
				Character = TEXT('_');
			}
		}
		const FString Base = FString(ModelImpl::ProjectRoot) / TEXT("DreamWorld/Styles") / Name;
		FString Package = Base;
		for (int32 Number = 2; !CheckCopyName(Package).IsEmpty() && Number < 1000; ++Number)
		{
			Package = FString::Printf(TEXT("%s_%d"), *Base, Number);
		}
		return Package;
	}

	FText FModel::CheckCopyName(const FString& PackageName)
	{
		FText Reason;
		if (!FPackageName::IsValidLongPackageName(PackageName, false, &Reason))
		{
			return Reason;
		}
		if (!PackageName.StartsWith(ModelImpl::ProjectRoot))
		{
			return LOCTEXT("CopyOutside", "The copy has to be in the project's own content (/Game).");
		}
		const FString AssetName = FPackageName::GetShortName(PackageName);
		if (!FName(*AssetName).IsValidObjectName(Reason))
		{
			return Reason;
		}
		bool bTaken = FPackageName::DoesPackageExist(PackageName);
		if (const UPackage* Package = FindPackage(nullptr, *PackageName))
		{
			// (An empty package is what a deleted asset leaves behind.)
			ForEachObjectWithPackage(Package, [&bTaken, Package](UObject* Object)
			{
				bTaken |= Object->GetOuter() == Package && !Object->HasAnyFlags(RF_Transient) && IsValid(Object);
				return !bTaken;
			}, EGetObjectsFlags::None);
		}
		TArray<FAssetData> Assets;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*PackageName), Assets);
		if (bTaken || !Assets.IsEmpty())
		{
			return FText::Format(LOCTEXT("CopyTaken", "There is already something called {0}. Nothing was overwritten."), FText::FromString(PackageName));
		}
		return FText::GetEmpty();
	}

	FOutcome FModel::CopyStyle(const FTarget& Of, const FString& PackageName)
	{
		ADreamSky* Sky = GetSky();
		UDreamSkyStyle* Source = GetStyle();
		if (!Sky || !Source)
		{
			return { false, LockReason(ELock::NoSky) };
		}
		if (IsPlaying())
		{
			return { false, LOCTEXT("CopyPlaying", "Stop playing before copying the style.") };
		}
		if (!(Of == GetTarget()))
		{
			return { false, LOCTEXT("CopyChanged", "The sky or its style changed in the meantime. Nothing was copied.") };
		}
		if (const FText Taken = CheckCopyName(PackageName); !Taken.IsEmpty())
		{
			return { false, Taken };
		}

		// As duplicating in the Content Browser does (ObjectTools::DuplicateSingleObject), without its way of overwriting
		// what is there and without saving. The baked sky table (a soft reference to an asset of its own) stays the
		// source's, as it does there.
		UPackage* Package = CreatePackage(*PackageName);
		const FName AssetName(*FPackageName::GetShortName(PackageName));
		UDreamSkyStyle* Copy = nullptr;
		if (Source->IsTemplate())
		{
			// A new style has the defaults' values; a duplicate of the class defaults would have their flags as well.
			Copy = NewObject<UDreamSkyStyle>(Package, Source->GetClass(), AssetName);
		}
		else
		{
			FObjectDuplicationParameters Parameters = InitStaticDuplicateObjectParams(Source, Package, AssetName);
			Copy = Cast<UDreamSkyStyle>(StaticDuplicateObjectEx(Parameters));
		}
		if (!Copy)
		{
			return { false, FText::Format(LOCTEXT("CopyFailed", "{0} could not be made."), FText::FromString(PackageName)) };
		}
		Copy->ClearFlags(RF_Transient);
		Copy->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Copy);
		Copy->MarkPackageDirty();
		if (const EDreamSkyLensFlarePreset* Last = Settings->FlarePresets.Find(Source->GetPathName()))
		{
			const EDreamSkyLensFlarePreset Preset = *Last;
			Settings->FlarePresets.Add(Copy->GetPathName(), Preset);
			Settings->Save();
		}

		{
			const FScopedTransaction Transaction(LOCTEXT("UseCopy", "Use a Copy of the Style"));
			FProperty* Property = FindFProperty<FProperty>(ADreamSky::StaticClass(), GET_MEMBER_NAME_CHECKED(ADreamSky, Style));
			Sky->Modify();
			Sky->PreEditChange(Property);
			Sky->Style = Copy;
			FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
			Sky->PostEditChangeProperty(Event);
		}
		return { true, FText::Format(LOCTEXT("Copied", "{0} now uses {1}. Neither the level nor the copy is saved yet. Undo gives the sky its old style back, but the new asset stays."),
			FText::FromString(Sky->GetActorLabel()), FText::FromString(PackageName)) };
	}

	bool FModel::IsStyleUnsaved() const
	{
		const UDreamSkyStyle* Style = GetStyle();
		return Style && Style->IsAsset() && Style->GetPackage()->IsDirty();
	}

	bool FModel::IsSkyUnsaved() const
	{
		const ADreamSky* Sky = GetSky();
		return Sky && Sky->GetPackage()->IsDirty();
	}

	bool FModel::MatchesContext(const FTransactionContext& InContext, const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const
	{
		return TransactionObjectContexts.ContainsByPredicate([](const TPair<UObject*, FTransactionObjectEvent>& Changed)
		{
			if (!Changed.Key)
			{
				return false;
			}
			if (Changed.Key->IsA<ADreamSky>() || Changed.Key->IsA<UDreamSkyStyle>() || Changed.Key->IsA<UDeveloperSettings>())
			{
				return true;
			}
			// The level's other actors some card shows settings of.
			return GetCards().ContainsByPredicate([&Changed](const FCard& Card)
			{
				return Card.Parts.ContainsByPredicate([&Changed](const FPart& Part)
				{
					const UClass* Class = Part.Actor.IsEmpty() ? nullptr : Part.OwnerClass();
					return Class && Changed.Key->IsA(Class);
				});
			});
		});
	}

	void FModel::AddReferencedObjects(FReferenceCollector& Collector)
	{
		Collector.AddReferencedObject(Settings);
	}
}

#undef LOCTEXT_NAMESPACE
