// Copyright DreamMoon. All Rights Reserved.

// The Dream World Panel: which settings it has, what it edits and what it never does. None of it draws anything. Each
// test makes its assets in a new folder, /Game/DreamWorldPanelTest_..., and cleans up what it made itself, each by its
// name, and nothing else (FTestLevel). Two of them write files there: ended while they do (a crash), those are left.

#include "DreamTuningPanel.h"
#include "DreamTuningSettings.h"
#include "DreamSkyDetails.h"
#include "DreamSkyModifier.h"
#include "DreamSky.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyWhy.h"
#include "DreamWorldSubsystem.h"
#include "DreamWeatherCloudPaint.h"
#include "DreamQATestShared.h"

#include "Algo/AllOf.h"
#include "Algo/Count.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "DirectoryWatcherModule.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "IDetailTreeNode.h"
#include "IDetailsView.h"
#include "IDirectoryWatcher.h"
#include "IAssetTools.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "IPropertyRowGenerator.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "PropertyPath.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/StructuredArchive.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DreamWorld::Tuning::PanelTests
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** The name of a test's folder: this, and something new each time. */
	static const TCHAR* const FolderPrefix = TEXT("DreamWorldPanelTest_");

	static FString NewFolder()
	{
		return FString::Printf(TEXT("/Game/%s%s/"), FolderPrefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	/** Where a folder is on disk: the full path, with no slash at its end. */
	static FString DirectoryOf(const FString& Folder)
	{
		FString Directory = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Folder));
		FPaths::NormalizeDirectoryName(Directory);
		return Directory;
	}

	static FString AssetFileOf(const FString& Package)
	{
		return FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Package, FPackageName::GetAssetPackageExtension()));
	}

	/** Whether a package has this name already, on disk, in memory or in the asset registry. */
	static bool IsTaken(const FString& Package)
	{
		TArray<FAssetData> Assets;
		IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*Package), Assets);
		return !Assets.IsEmpty() || FindPackage(nullptr, *Package) || FPackageName::DoesPackageExist(Package) || IFileManager::Get().FileExists(*AssetFileOf(Package));
	}

	/** The packages the asset registry has in a folder. */
	static TArray<FString> FindRegistered(const FString& Folder)
	{
		TArray<FString> Packages;
		TArray<FAssetData> Registered;
		IAssetRegistry::GetChecked().GetAssetsByPath(FName(*Folder.LeftChop(1)), Registered, true);
		for (const FAssetData& Asset : Registered)
		{
			Packages.AddUnique(Asset.PackageName.ToString());
		}
		Packages.Sort();
		return Packages;
	}

	/** What a folder holds, on disk, in memory or (unless left out) in the asset registry, but for these packages and files. */
	static TArray<FString> FindOthers(const FString& Folder, const TArray<FString>& Packages, const TArray<FString>& Files, bool bRegistry = true)
	{
		TArray<FString> Others;
		TArray<FString> OnDisk;
		IFileManager::Get().FindFilesRecursive(OnDisk, *DirectoryOf(Folder), TEXT("*"), true, true);
		for (const FString& Path : OnDisk)
		{
			if (!Files.ContainsByPredicate([&Path](const FString& File) { return FPaths::IsSamePath(File, Path); }))
			{
				Others.AddUnique(Path);
			}
		}
		auto AddPackage = [&Others, &Packages](const FString& Package)
		{
			if (!Packages.Contains(Package))
			{
				Others.AddUnique(Package);
			}
		};
		TArray<FString> InMemory;
		ForEachObjectOfClass(UPackage::StaticClass(), [&Folder, &InMemory](UObject* Package)
		{
			if (IsValid(Package) && Package->GetName().StartsWith(Folder))
			{
				InMemory.Add(Package->GetName());
			}
		});
		for (const FString& Package : InMemory)
		{
			AddPackage(Package);
		}
		if (bRegistry)
		{
			for (const FString& Package : FindRegistered(Folder))
			{
				AddPackage(Package);
			}
		}
		return Others;
	}

	/** The same of all of it; a directory is there even while it is empty. */
	static TArray<FString> FindContents(const FString& Folder, bool bRegistry = true)
	{
		TArray<FString> Contents = FindOthers(Folder, {}, {}, bRegistry);
		const FString Directory = DirectoryOf(Folder);
		if (IFileManager::Get().DirectoryExists(*Directory) || IFileManager::Get().FileExists(*Directory))
		{
			Contents.AddUnique(Directory);
		}
		return Contents;
	}

	/**
	 * Whether something on disk is sure to be no link of any kind: what cannot be looked at, or has too long a path to be,
	 * may be one. (IsSymlink takes what it cannot look at for none. The directories above it are not looked at.)
	 */
	static bool IsNoLink(const FString& Path)
	{
		return Path.Len() < 260 && IFileManager::Get().GetStatData(*Path).bIsValid
			&& FPlatformFileManager::Get().GetPlatformFile().IsSymlink(*Path) == ESymlinkResult::NonSymlink;
	}

	/** A file a test writes, by its full path. Listed before it is written; its hash once it has been, whole. */
	struct FWrittenFile
	{
		FString Path;
		FMD5Hash Hash;
	};

	/**
	 * Deletes one file of a test's: only right in the directory made for it, neither of them a link, and only as it was
	 * written. Why it was left when it was, else nothing.
	 */
	static FString DeleteWritten(const FWrittenFile& File, const FString& Directory)
	{
		if (!IFileManager::Get().FileExists(*File.Path))
		{
			return FString();
		}
		if (!File.Hash.IsValid())
		{
			return FString::Printf(TEXT("%s was never written whole: left as it is"), *File.Path);
		}
		if (!FPaths::GetCleanFilename(Directory).StartsWith(FolderPrefix) || !FPaths::IsSamePath(FPaths::GetPath(File.Path), Directory))
		{
			return FString::Printf(TEXT("%s is not in the test's own directory, %s: left as it is"), *File.Path, *Directory);
		}
		if (!IsNoLink(Directory) || !IsNoLink(File.Path))
		{
			return FString::Printf(TEXT("%s or its directory is a link, or may be one: left as it is"), *File.Path);
		}
		// (Two hashes that are not valid are equal.)
		const FMD5Hash Now = FMD5Hash::HashFile(*File.Path);
		if (!Now.IsValid() || Now != File.Hash)
		{
			return FString::Printf(TEXT("%s is not as it was written: left as it is"), *File.Path);
		}
		return IFileManager::Get().Delete(*File.Path, true, false, true) ? FString() : FString::Printf(TEXT("%s could not be deleted"), *File.Path);
	}

	/** Deletes a directory made for a test when there is nothing in it, and never what is in it. */
	static void DeleteIfEmpty(const FString& Directory)
	{
		if (!FPaths::GetCleanFilename(Directory).StartsWith(FolderPrefix) || !IFileManager::Get().DirectoryExists(*Directory) || !IsNoLink(Directory))
		{
			return;
		}
		bool bEmpty = true;
		IFileManager::Get().IterateDirectory(*Directory, [&bEmpty](const TCHAR*, bool)
		{
			bEmpty = false;
			return false;
		});
		if (bEmpty)
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, false);
		}
	}

	/** Saves a package to a file there is not yet, listed in Files first. Why it did not when it did not, else nothing. */
	static FString SaveNew(UObject& Asset, const FString& Directory, TArray<FWrittenFile>& Files)
	{
		const FString Path = AssetFileOf(Asset.GetPackage()->GetName());
		if (!FPaths::IsSamePath(FPaths::GetPath(Path), Directory) || (IFileManager::Get().DirectoryExists(*Directory) && !IsNoLink(Directory)))
		{
			return FString::Printf(TEXT("%s is not in the test's own directory, %s, or that is a link: not saved"), *Path, *Directory);
		}
		if (IFileManager::Get().FileExists(*Path))
		{
			return FString::Printf(TEXT("%s is there already: not written over"), *Path);
		}
		const int32 Index = Files.Add(FWrittenFile{ Path });
		FSavePackageArgs Save;
		Save.TopLevelFlags = RF_Public | RF_Standalone;
		Save.SaveFlags = SAVE_NoError;
		if (UPackage::SavePackage(Asset.GetPackage(), &Asset, *Path, Save))
		{
			Files[Index].Hash = FMD5Hash::HashFile(*Path);
		}
		return Files[Index].Hash.IsValid() ? FString() : FString::Printf(TEXT("%s was not saved whole: what there is of it is left"), *Path);
	}

	/** Whether a package has a file, or had one: there now, or listed as written (if only to be). */
	static bool HasHadFile(const FString& Package, const TArray<FWrittenFile>& Files)
	{
		const FString Path = AssetFileOf(Package);
		return IFileManager::Get().FileExists(*Path) || Files.ContainsByPredicate([&Path](const FWrittenFile& File) { return FPaths::IsSamePath(File.Path, Path); });
	}

	/**
	 * What the asset registry does about a test's folders after they were cleaned up. It is told of their files later, as
	 * the editor goes on, by the directory watcher. That it has nothing of them then shows nothing unless it has been told,
	 * so this is told too: the same directory watched in the same way is one watch, which tells those that came later
	 * after those that came before, as the registry did. What it warns of about these folders, and no others, fails the test.
	 */
	struct FRegistryCheck final : public FOutputDevice
	{
		FRegistryCheck()
			: Content(FPaths::CreateStandardFilename(FPackageName::LongPackageNameToFilename(TEXT("/Game/"))))
		{
			GLog->AddOutputDevice(this);
			if (IDirectoryWatcher* Watcher = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")).Get())
			{
				Watcher->RegisterDirectoryChangedCallback_Handle(Content, IDirectoryWatcher::FDirectoryChanged::CreateRaw(this, &FRegistryCheck::HandleChanges),
					Handle, IDirectoryWatcher::WatchOptions::IncludeDirectoryChanges);
			}
		}

		virtual ~FRegistryCheck() override
		{
			FDirectoryWatcherModule* Module = FModuleManager::GetModulePtr<FDirectoryWatcherModule>(TEXT("DirectoryWatcher"));
			if (IDirectoryWatcher* Watcher = Module && Handle.IsValid() ? Module->Get() : nullptr)
			{
				Watcher->UnregisterDirectoryChangedCallback_Handle(Content, Handle);
			}
			GLog->RemoveOutputDevice(this);
		}

		UE_NONCOPYABLE(FRegistryCheck);

		bool IsWatching() const { return Handle.IsValid() && GLog->IsRedirectingTo(const_cast<FRegistryCheck*>(this)); }

		/** Whether it has been told so of a file it waits for; and how much it has been told of the folders in all. */
		bool HasHeard(const FString& Path, const TCHAR* Event) const
		{
			const FTold* File = Told.FindByPredicate([&Path](const FTold& Each) { return FPaths::IsSamePath(Each.Path, Path); });
			return File && File->Events.Contains(Event);
		}
		int32 HeardInAll() const { return Heard; }

		/** The files of the test there are: it waits to be told of those that are packages', that they came and then went. */
		void AddFiles(const TArray<FString>& Files)
		{
			for (const FString& File : Files)
			{
				FString Package;
				if (FPackageName::IsPackageExtension(*FPaths::GetExtension(File, true)) && !FindFile(File) && FPackageName::TryConvertFilenameToLongPackageName(File, Package))
				{
					Told.Add(FTold{ File, Package });
				}
			}
		}

		/** A folder new to the test, looked at from before anything is in it. */
		FString AddFolder()
		{
			FScopeLock Lock(&Section);
			return Folders.Add_GetRef(NewFolder());
		}

		/** Whether a line of the log is a warning or an error of the asset registry's about one of the folders. */
		bool IsAbout(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) const
		{
			const int32 Level = Verbosity & ELogVerbosity::VerbosityMask;
			if (Category != FName(TEXT("LogAssetRegistry")) || Level < ELogVerbosity::Fatal || Level > ELogVerbosity::Warning)
			{
				return false;
			}
			FScopeLock Lock(&Section);
			return Folders.ContainsByPredicate([Message](const FString& Folder) { return FCString::Stristr(Message, *FPackageName::GetShortName(Folder.LeftChop(1))) != nullptr; });
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (IsAbout(Message, Verbosity, Category))
			{
				FScopeLock Lock(&Section);
				Lines.Add(Message);
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }

		/**
		 * Once a frame, after the test: whether it is over. Told of every file that it came and, last, that it went, and then
		 * of nothing more about the folders, with nothing in the registry, for 2 s and 10 frames. All of it within 10 s.
		 */
		bool Update(FAutomationTestBase& Test)
		{
			const double Now = FPlatformTime::Seconds();
			TArray<FString> Left;
			for (const FString& Folder : Folders)
			{
				Left.Append(FindRegistered(Folder));
			}
			TArray<FString> Events;
			bool bAll = !bLost && !Told.IsEmpty();
			for (const FTold& File : Told)
			{
				// (What it has of the package itself, too, not its assets alone.)
				FAssetPackageData Data;
				const UE::AssetRegistry::EExists Exists = IAssetRegistry::GetChecked().TryGetAssetPackageData(FName(*File.Package), Data);
				if (Exists != UE::AssetRegistry::EExists::DoesNotExist)
				{
					Left.AddUnique(Exists == UE::AssetRegistry::EExists::Exists ? File.Package : File.Package + TEXT(" (or not: unknown)"));
				}
				bAll &= File.Events.Contains(TEXT("added")) && File.Events.Last() == TEXT("removed");
				Events.Add(FString::Printf(TEXT("%s: %s"), *File.Package, *FString::Join(File.Events, TEXT(" "))));
			}
			if (Started == 0.0)
			{
				Started = Now;
			}
			if (bTold || !bAll || !Left.IsEmpty())
			{
				QuietSince = Now;
				QuietFrames = 0;
				bTold = false;
			}
			else
			{
				++QuietFrames;
			}
			const bool bOver = QuietFrames >= 10 && Now - QuietSince >= 2.0;
			const bool bLate = Now - Started > 10.0;
			if (!bOver && !bLate)
			{
				return false;
			}
			const FString What = FString::Printf(TEXT("%.1f s after the test, quiet for %.1f s and %d frames; lost events: %d; told: %s; left in the registry: %s"),
				Now - Started, Now - QuietSince, QuietFrames, int32(bLost), *FString::Join(Events, TEXT(", ")), *FString::Join(Left, TEXT(", ")));
			Test.AddInfo(What);
			Test.TestTrue(FString::Printf(TEXT("the registry is told of all the files, in time, and has nothing of them (%s)"), *What), bOver && !bLate);
			GLog->FlushThreadedLogs();
			FScopeLock Lock(&Section);
			for (const FString& Line : Lines)
			{
				Test.AddError(FString::Printf(TEXT("the asset registry: %s"), *Line));
			}
			return true;
		}

	private:
		/** A package's file, and what there was told of it, in order. */
		struct FTold
		{
			FString Path;
			FString Package;
			TArray<FString> Events;
		};

		FTold* FindFile(const FString& Path)
		{
			return Told.FindByPredicate([&Path](const FTold& File) { return FPaths::IsSamePath(File.Path, Path); });
		}

		void HandleChanges(const TArray<FFileChangeData>& Changes)
		{
			for (const FFileChangeData& Change : Changes)
			{
				const FString Path = FPaths::ConvertRelativePathToFull(Change.Filename);
				// (A rescan stands for events that were lost, of any of the files.)
				bLost |= Change.Action == FFileChangeData::FCA_RescanRequired;
				const bool bAboutFolders = Folders.ContainsByPredicate([&Path](const FString& Folder) { return FPaths::IsSamePath(Path, DirectoryOf(Folder)) || FPaths::IsUnderDirectory(Path, DirectoryOf(Folder)); });
				bTold |= bAboutFolders;
				Heard += bAboutFolders ? 1 : 0;
				if (FTold* File = FindFile(Path))
				{
					File->Events.Add(Change.Action == FFileChangeData::FCA_Added ? TEXT("added") : Change.Action == FFileChangeData::FCA_Removed ? TEXT("removed")
						: Change.Action == FFileChangeData::FCA_Modified ? TEXT("modified") : TEXT("other"));
				}
			}
		}

		const FString Content;
		FDelegateHandle Handle;
		TArray<FTold> Told;
		bool bTold = false;
		bool bLost = false;
		mutable FCriticalSection Section;
		TArray<FString> Folders;
		TArray<FString> Lines;
		double Started = 0.0;
		double QuietSince = 0.0;
		int32 QuietFrames = 0;
		int32 Heard = 0;
	};

	static const FCard& CardOf(FName Member)
	{
		return *GetCards().FindByPredicate([Member](const FCard& C) { return C.Member == Member; });
	}

	/**
	 * A new level in the editor, the test's own settings, and a new folder for its assets. It begins only when there is
	 * nothing in that folder. It cleans up only what was made through it, and nothing for where it is: an object under a
	 * name that was free (NewName), by its name and itself (Own), and a file as it was written. What else has come to be
	 * there stays, and so does a level that is not the test's.
	 */
	struct FTestLevel
	{
		TWeakObjectPtr<UWorld> World;
		TStrongObjectPtr<UDreamTuningSettings> Settings;
		const TArray<FString> UsersFavourites = GetDefault<UDreamTuningSettings>()->Favourites;

		/** What goes wrong fails the test, or goes to InProblems (for the test of this itself). */
		explicit FTestLevel(FAutomationTestBase& InTest, const FString& InFolder = NewFolder(), TArray<FString>* InProblems = nullptr)
			: Settings(NewObject<UDreamTuningSettings>())
			, Test(InTest)
			, Folder(InFolder)
			, Directory(DirectoryOf(InFolder))
			, Problems(InProblems)
		{
			// (Its user's own are in a new object too: they are the class' defaults.)
			Settings->Favourites.Reset();
			Settings->FlarePresets.Reset();
			Settings->CollapsedCards.Reset();
			Settings->ShownOverrides.Reset();
			// The panel itself, open in this editor, would take what the tests do to its sky for its user's doing, and note it
			// in their own settings: with it open none of them begins.
			// (Tools/TestHost/Invoke-DreamDynamicWorldTests.ps1 counts the tests that say this: change the two together.)
			if (FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(PanelTabName)).IsValid())
			{
				Report(TEXT("the Dream World Panel is open in this editor, and would note what the test does in your own settings: close it first"));
				return;
			}
			const TArray<FString> Contents = FindContents(Folder);
			if (!Contents.IsEmpty())
			{
				Report(FString::Printf(TEXT("%s is not empty, so the test does not begin, and leaves it as it is: %s"), *Folder, *FString::Join(Contents, TEXT(", "))));
				return;
			}
			bBegun = true;
			GEditor->ResetTransaction(FText::FromString(TEXT("Dream World Panel test")));
			NewLevel();
		}

		~FTestLevel()
		{
			if (!bBegun)
			{
				return;
			}
			for (const FWrittenFile& File : Files)
			{
				if (const FString Left = DeleteWritten(File, Directory); !Left.IsEmpty())
				{
					Report(Left);
				}
			}
			if (!Files.IsEmpty())
			{
				DeleteIfEmpty(Directory);
			}

			TArray<UObject*> Mine;
			for (const TWeakObjectPtr<UObject>& Object : Owned)
			{
				if (Object.IsValid() && Names.Contains(Object->GetPackage()->GetName()))
				{
					Mine.Add(Object.Get());
				}
			}
			if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
			{
				// Cut short while playing, which still uses them: nothing is taken away under it. They are not kept any
				// longer, nor are they to be saved.
				for (UObject* Object : Mine)
				{
					Object->ClearFlags(RF_Standalone);
					Object->GetPackage()->SetDirtyFlag(false);
				}
				if (GEditor->IsPlaySessionRequestQueued())
				{
					GEditor->CancelRequestPlaySession();
				}
				if (GEditor->PlayWorld)
				{
					GEditor->RequestEndPlayMap();
				}
				Report(TEXT("it ended while playing: its level and its assets in memory are left"));
				return;
			}

			if (World.IsValid() && World.Get() == GEditor->GetEditorWorldContext().World())
			{
				FAutomationEditorCommonUtils::CreateNewMap();
			}
			GEditor->ResetTransaction(FText::FromString(TEXT("Dream World Panel test")));
			for (UObject* Object : Mine)
			{
				Discard(*Object, HasHadFile(Object->GetPackage()->GetName(), Files));
			}
			TArray<FString> Unknown;
			for (const FString& Name : Names)
			{
				if (const UPackage* Package = FindPackage(nullptr, *Name))
				{
					ForEachObjectWithPackage(Package, [&Unknown](UObject* Object)
					{
						if (IsValid(Object) && Object->IsAsset())
						{
							Unknown.Add(Object->GetPathName());
						}
						return true;
					}, EGetObjectsFlags::None);
				}
			}
			for (const FString& Object : Unknown)
			{
				Report(FString::Printf(TEXT("%s is not known to be the test's: left as it is"), *Object));
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}

		UE_NONCOPYABLE(FTestLevel);

		/** Whether it has begun: a test that has not stops there. */
		bool HasBegun() const { return bBegun; }

		/** Opens a new level in place of the one there is. */
		void NewLevel()
		{
			World = FAutomationEditorCommonUtils::CreateNewMap();
		}

		/** A package's name for this test alone, found free just now; empty when it is not. */
		FString NewName(const TCHAR* Name)
		{
			const FString Package = Folder + Name;
			if (!bBegun || Names.Contains(Package) || IsTaken(Package))
			{
				Report(FString::Printf(TEXT("%s is no new name for this test"), *Package));
				return FString();
			}
			Names.Add(Package);
			return Package;
		}

		/** A new package under a new name, or the transient one: never one that was there. */
		UPackage* AddPackage(const TCHAR* Name)
		{
			const FString Package = NewName(Name);
			return Package.IsEmpty() ? GetTransientPackage() : CreatePackage(*Package);
		}

		/** An asset made under one of the test's names: the test's to clean up. */
		void Own(UObject* Object)
		{
			if (Object && Object->IsAsset() && Names.Contains(Object->GetPackage()->GetName()))
			{
				Owned.AddUnique(Object);
			}
			else
			{
				Report(FString::Printf(TEXT("%s was not made under one of the test's names"), *GetPathNameSafe(Object)));
			}
		}

		/** As FModel::CopyStyle, of what the model is on: the copy is the test's. */
		FOutcome CopyStyle(FModel& Model, const FString& Package)
		{
			const FOutcome Outcome = Model.CopyStyle(Model.GetTarget(), Package);
			if (Outcome.bOk)
			{
				Own(Model.GetStyle());
			}
			return Outcome;
		}

		/** Saves an asset of the test's to a new file; its path, or nothing. */
		FString Save(UObject& Asset)
		{
			if (!Owned.Contains(TWeakObjectPtr<UObject>(&Asset)) || !Names.Contains(Asset.GetPackage()->GetName()))
			{
				Report(FString::Printf(TEXT("%s is not the test's: not saved"), *Asset.GetPathName()));
				return FString();
			}
			if (const FString Failed = SaveNew(Asset, Directory, Files); !Failed.IsEmpty())
			{
				Report(Failed);
				return FString();
			}
			return Files.Last().Path;
		}

		/** Deletes a file of the test's now, as at its end would: only as it was written. Whether it is gone. */
		bool DeleteOwnFile(const FString& Path)
		{
			const FWrittenFile* File = Files.FindByPredicate([&Path](const FWrittenFile& Written) { return FPaths::IsSamePath(Written.Path, Path); });
			const FString Left = File ? DeleteWritten(*File, Directory) : FString::Printf(TEXT("%s was not written by the test: left as it is"), *Path);
			if (!Left.IsEmpty())
			{
				Report(Left);
			}
			return Left.IsEmpty() && !IFileManager::Get().FileExists(*Path);
		}

		/**
		 * A file the editor is to write for the test (the asset tools save what they rename): listed before, by its name,
		 * in the test's own directory and where there is none yet; its hash once it is written (TakeHash).
		 */
		bool ExpectFile(const FString& Path)
		{
			if (!FPaths::IsSamePath(FPaths::GetPath(Path), Directory) || IFileManager::Get().FileExists(*Path))
			{
				Report(FString::Printf(TEXT("%s is not in the test's own directory, %s, or is there already: not expected"), *Path, *Directory));
				return false;
			}
			Files.Add(FWrittenFile{ Path });
			return true;
		}

		/**
		 * The hash anew of a file of the test's that the editor has written over (renaming a saved asset can leave a
		 * redirector in its old file): only one already listed, in the test's own directory. Whether it is there.
		 */
		bool TakeHashAgain(const FString& Path)
		{
			FWrittenFile* File = Files.FindByPredicate([&Path](const FWrittenFile& Written) { return FPaths::IsSamePath(Written.Path, Path); });
			if (!File || !FPaths::IsSamePath(FPaths::GetPath(Path), Directory) || !IFileManager::Get().FileExists(*Path))
			{
				return false;
			}
			File->Hash = FMD5Hash::HashFile(*Path);
			return File->Hash.IsValid();
		}

		/** The hash of a file the editor has written as expected; whether it is there. */
		bool TakeHash(const FString& Path)
		{
			FWrittenFile* File = Files.FindByPredicate([&Path](const FWrittenFile& Written) { return FPaths::IsSamePath(Written.Path, Path); });
			if (!File || File->Hash.IsValid() || !IFileManager::Get().FileExists(*Path))
			{
				return false;
			}
			File->Hash = FMD5Hash::HashFile(*Path);
			return File->Hash.IsValid();
		}

		/** Out of memory at the next collection (its package too, unless it holds something else), and, unless it has or had
		 *  a file, out of the asset registry. (That sees to what had a file itself, once it is told that the file is gone.
		 *  Were it told that the asset is deleted first, it would warn that the file was written after that.) */
		static void Discard(UObject& Object, bool bHasHadFile = false)
		{
			UPackage* Package = Object.GetPackage();
			if (!bHasHadFile)
			{
				FAssetRegistryModule::AssetDeleted(&Object);
			}
			Object.ClearFlags(RF_Public | RF_Standalone);
			Object.MarkAsGarbage();
			bool bOthers = false;
			ForEachObjectWithPackage(Package, [&bOthers](UObject* Other)
			{
				bOthers |= IsValid(Other);
				return !bOthers;
			}, EGetObjectsFlags::None);
			if (!bOthers)
			{
				Package->SetDirtyFlag(false);
				Package->MarkAsGarbage();
			}
		}

		ADreamSky* AddSky() const
		{
			FActorSpawnParameters Parameters;
			Parameters.ObjectFlags |= RF_Transactional;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return GEditor->GetEditorWorldContext().World()->SpawnActor<ADreamSky>(Parameters);
		}

		/** A style in the project, not saved. (Under a name that is not new: one that is no asset, in no one's way.) */
		UDreamSkyStyle* AddStyle(const TCHAR* Name)
		{
			UPackage* Package = AddPackage(Name);
			if (Package == GetTransientPackage())
			{
				return NewObject<UDreamSkyStyle>(Package);
			}
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(Package, Name, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Style);
			Own(Style);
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

	private:
		void Report(const FString& Problem) const
		{
			if (Problems)
			{
				Problems->Add(Problem);
			}
			else
			{
				Test.AddError(Problem);
			}
		}

		FAutomationTestBase& Test;
		const FString Folder;
		const FString Directory;
		TArray<FString>* Problems = nullptr;
		bool bBegun = false;
		TSet<FString> Names;
		TArray<TWeakObjectPtr<UObject>> Owned;
		TArray<FWrittenFile> Files;
	};

	/**
	 * What a user may have in a folder by a test's name, no test's: a style not saved, a saved one and a text file. Only
	 * for DreamWorld.Tuning.OwnAssets, to see that they stay, in folders new to it. It makes none where there is something,
	 * and cleans up each of them by name, as it was put, as FTestLevel does.
	 */
	struct FStrangers
	{
		FStrangers(FAutomationTestBase& InTest, const FString& InFolder)
			: Test(InTest)
			, Folder(InFolder)
			, Directory(DirectoryOf(InFolder))
		{
		}

		~FStrangers()
		{
			for (const FWrittenFile& File : Files)
			{
				if (const FString Left = DeleteWritten(File, Directory); !Left.IsEmpty())
				{
					Test.AddError(Left);
				}
			}
			if (!Files.IsEmpty())
			{
				DeleteIfEmpty(Directory);
			}
			for (const FStyle& Style : Styles)
			{
				if (Style.Object.IsValid() && Style.Object->GetPackage()->GetName() == Style.Package)
				{
					FTestLevel::Discard(*Style.Object, HasHadFile(Style.Package, Files));
				}
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}

		UE_NONCOPYABLE(FStrangers);

		/** Puts them there. False when any of them could not be, or not where nothing was. */
		bool Make(bool bUnsaved, bool bSaved, bool bText)
		{
			if (bUnsaved && !AddStyle(TEXT("DS_TheirsUnsaved")))
			{
				return false;
			}
			if (bSaved)
			{
				UDreamSkyStyle* Style = AddStyle(TEXT("DS_Theirs"));
				const FString Failed = Style ? SaveNew(*Style, Directory, Files) : FString();
				if (!Style || !Test.TestEqual(TEXT("why theirs was not saved"), Failed, FString()))
				{
					return false;
				}
			}
			return !bText || AddText(TEXT("theirs.txt"));
		}

		/** Writes a text of theirs to a file there is not yet. (Looked for first: writing one replaces what is there.) */
		bool AddText(const TCHAR* Name)
		{
			const FString Path = Directory / Name;
			if (!Test.TestFalse(FString::Printf(TEXT("%s is there already"), *Path), IFileManager::Get().FileExists(*Path))
				|| !Test.TestTrue(TEXT("their directory is no link"), !IFileManager::Get().DirectoryExists(*Directory) || IsNoLink(Directory)))
			{
				return false;
			}
			const int32 Index = Files.Add(FWrittenFile{ Path });
			if (FFileHelper::SaveStringToFile(TEXT("theirs"), *Path))
			{
				Files[Index].Hash = FMD5Hash::HashFile(*Path);
			}
			return Test.TestTrue(FString::Printf(TEXT("%s is written"), *Path), Files[Index].Hash.IsValid());
		}

		/** What of them is gone, or is not as it was put there; nothing when all of it is. */
		FString Missing() const
		{
			TArray<FString> Gone;
			for (const FStyle& Style : Styles)
			{
				const UDreamSkyStyle* Object = Style.Object.Get();
				if (!Object || Object->GetPackage()->GetName() != Style.Package || !Object->HasAllFlags(RF_Public | RF_Standalone) || Object->LensDirt.Intensity != 5.0f)
				{
					Gone.Add(Style.Package);
				}
			}
			for (const FWrittenFile& File : Files)
			{
				const FMD5Hash Now = FMD5Hash::HashFile(*File.Path);
				if (!Now.IsValid() || Now != File.Hash)
				{
					Gone.Add(File.Path);
				}
			}
			return FString::Join(Gone, TEXT(", "));
		}

		void List(TArray<FString>& OutPackages, TArray<FString>& OutFiles) const
		{
			for (const FStyle& Style : Styles)
			{
				OutPackages.Add(Style.Package);
			}
			for (const FWrittenFile& File : Files)
			{
				OutFiles.Add(File.Path);
			}
		}

	private:
		struct FStyle
		{
			FString Package;
			TWeakObjectPtr<UDreamSkyStyle> Object;
		};

		UDreamSkyStyle* AddStyle(const TCHAR* Name)
		{
			const FString Package = Folder + Name;
			if (!Test.TestFalse(FString::Printf(TEXT("%s is there already"), *Package), IsTaken(Package)))
			{
				return nullptr;
			}
			UDreamSkyStyle* Style = NewObject<UDreamSkyStyle>(CreatePackage(*Package), Name, RF_Public | RF_Standalone);
			Style->LensDirt.Intensity = 5.0f;
			FAssetRegistryModule::AssetCreated(Style);
			Styles.Add(FStyle{ Package, Style });
			return Style;
		}

		FAutomationTestBase& Test;
		const FString Folder;
		const FString Directory;
		TArray<FStyle> Styles;
		TArray<FWrittenFile> Files;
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

	// The tests' own cleaning up (FTestLevel): what is not the test's is never taken away, wherever it is.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningOwnAssetsTest, "DreamWorld.Tuning.OwnAssets", Flags)
	bool FDreamTuningOwnAssetsTest::RunTest(const FString& Parameters)
	{
		// The registry's first scan of the project, if it is not over yet: waited for (it cannot be for a while only) before
		// anything is timed. Not knowing all of the project after that is a failure: it could not tell what is gone.
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		const bool bWasScanning = AssetRegistry.IsLoadingAssets();
		const double ScanWait = FPlatformTime::Seconds();
		if (bWasScanning)
		{
			AssetRegistry.WaitForCompletion();
		}
		AddInfo(FString::Printf(TEXT("the registry's first scan: %s, waited for %.1f s"), bWasScanning ? TEXT("not over") : TEXT("over"), FPlatformTime::Seconds() - ScanWait));
		if (!TestTrue(TEXT("the registry knows all of the project"), !AssetRegistry.IsLoadingAssets() && AssetRegistry.IsSearchAllAssets()))
		{
			return false;
		}

		// The asset registry, for all of it, however it ends.
		const TSharedRef<FRegistryCheck> Registry = MakeShared<FRegistryCheck>();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Registry] { return Registry->Update(*this); }));
		const FString Watched = Registry->AddFolder();
		const FName RegistryLog(TEXT("LogAssetRegistry"));
		TestTrue(TEXT("the registry's warnings and errors about the test's folders are found, and nothing else"), Registry->IsWatching()
			&& Registry->IsAbout(*(Watched + TEXT("DS_Any")), ELogVerbosity::Warning, RegistryLog) && Registry->IsAbout(*(DirectoryOf(Watched) + TEXT("/DS_Any.uasset")), ELogVerbosity::Error, RegistryLog)
			&& !Registry->IsAbout(*Watched, ELogVerbosity::Display, RegistryLog) && !Registry->IsAbout(*Watched, ELogVerbosity::Warning, FName(TEXT("LogTemp")))
			&& !Registry->IsAbout(*NewFolder(), ELogVerbosity::Warning, RegistryLog));

		auto EditedWorld = [] { return GEditor->GetEditorWorldContext().World(); };
		// Before anything is cleaned up, what is there is told, and has to be what this test has put there, all of it.
		auto OnlyThese = [this, Registry](const FString& Folder, const FStrangers* Theirs, TArray<FString> Packages, TArray<FString> Files)
		{
			if (Theirs)
			{
				Theirs->List(Packages, Files);
			}
			Registry->AddFiles(Files);
			AddInfo(FString::Printf(TEXT("in %s: %s; put there by this test: %s, %s"), *Folder, *FString::Join(FindContents(Folder), TEXT(", ")),
				*FString::Join(Packages, TEXT(", ")), *FString::Join(Files, TEXT(", "))));
			return TestEqual(FString::Printf(TEXT("anything else in %s"), *Folder), FString::Join(FindOthers(Folder, Packages, Files), TEXT(", ")), FString());
		};
		// Every way out before that goes through here: what went wrong and all there is are told, and the level is let go of
		// without any of its cleaning up. (FStrangers then still cleans up what it put there, as it was put, and no more.)
		auto Stop = [this](const FString& Folder, const TArray<FString>& Problems, TUniquePtr<FTestLevel> Level)
		{
			for (const FString& Problem : Problems)
			{
				AddError(FString::Printf(TEXT("stopped, and what went wrong before: %s"), *Problem));
			}
			const TArray<FString> Contents = FindContents(Folder);
			AddError(FString::Printf(TEXT("stopped, with none of what is in %s cleaned up: %s"), *Folder,
				Contents.IsEmpty() ? TEXT("nothing") : *FString::Join(Contents, TEXT(", "))));
			AddError(TEXT("(That is before FStrangers cleans up what it put there itself, and only files still as they were put. The test's own is left.)"));
			(void)Level.Release();
			return false;
		};

		// Others by a test's name are told of, and left: nothing here shows whose they are.
		TArray<FString> Earlier;
		IFileManager::Get().FindFiles(Earlier, *(FPaths::ProjectContentDir() / FolderPrefix + TEXT("*")), false, true);
		if (!Earlier.IsEmpty())
		{
			AddInfo(FString::Printf(TEXT("there are other folders by a test's name, left as they are (by a test that was cut short? look before deleting any): %s"), *FString::Join(Earlier, TEXT(", "))));
		}

		// A folder that is not new, on disk or in memory alone or both: the test does not begin, and changes nothing.
		struct FCase { const TCHAR* Name; bool bUnsaved; bool bSaved; bool bText; };
		const FCase Cases[] = { { TEXT("a style not saved"), true, false, false }, { TEXT("a text file"), false, false, true }, { TEXT("all three"), true, true, true } };
		for (const FCase& Case : Cases)
		{
			const FString Folder = Registry->AddFolder();
			TUniquePtr<FStrangers> Theirs = MakeUnique<FStrangers>(*this, Folder);
			if (!Theirs->Make(Case.bUnsaved, Case.bSaved, Case.bText) || !OnlyThese(Folder, Theirs.Get(), {}, {}))
			{
				return Stop(Folder, {}, nullptr);
			}
			// (Not its address: a new level may get the address of the one it replaces.)
			const TWeakObjectPtr<UWorld> Before = EditedWorld();
			TArray<FString> Problems;
			{
				FTestLevel Level(*this, Folder, &Problems);
				TestTrue(FString::Printf(TEXT("%s in the folder: the test does not begin, and says so (%s)"), Case.Name, *FString::Join(Problems, TEXT("; "))),
					!Level.HasBegun() && Problems.Num() == 1 && Problems[0].Contains(Folder));
				TestTrue(FString::Printf(TEXT("%s: it gives no name"), Case.Name), Level.NewName(TEXT("DS_Any")).IsEmpty());
			}
			TestTrue(FString::Printf(TEXT("%s: nothing else went wrong (%s)"), Case.Name, *FString::Join(Problems, TEXT("; "))), Problems.Num() == 2);
			TestTrue(FString::Printf(TEXT("%s: the level is the same"), Case.Name), Before.IsValid() && EditedWorld() == Before.Get());
			TestEqual(FString::Printf(TEXT("%s: what is gone"), Case.Name), Theirs->Missing(), FString());
			Theirs.Reset();
			TestEqual(FString::Printf(TEXT("%s: what is left in memory and on disk"), Case.Name), FString::Join(FindContents(Folder, false), TEXT(", ")), FString());
		}

		// What has come to be in its folder since it began stays, and its own goes.
		{
			const FString Folder = Registry->AddFolder();
			{
				FStrangers Theirs(*this, Folder);
				TArray<FString> Problems;
				TUniquePtr<FTestLevel> Level = MakeUnique<FTestLevel>(*this, Folder, &Problems);
				if (!TestTrue(TEXT("in a new folder it begins"), Level->HasBegun() && Problems.IsEmpty()))
				{
					return Stop(Folder, Problems, MoveTemp(Level));
				}
				const TWeakObjectPtr<UDreamSkyStyle> Mine = Level->AddStyle(TEXT("DS_Mine"));
				UDreamSkyStyle* ToSave = Level->AddStyle(TEXT("DS_MineSaved"));
				const TWeakObjectPtr<UDreamSkyStyle> MineSaved = ToSave;
				const FString MineFile = Level->Save(*ToSave);
				const bool bMade = Theirs.Make(true, true, true);
				if (!bMade || !TestFalse(TEXT("its own is saved"), MineFile.IsEmpty())
					|| !OnlyThese(Folder, &Theirs, { Folder + TEXT("DS_Mine"), Folder + TEXT("DS_MineSaved") }, { MineFile }))
				{
					return Stop(Folder, Problems, MoveTemp(Level));
				}
				TestEqual(TEXT("what is wrong so far"), FString::Join(Problems, TEXT("; ")), FString());
				TestTrue(TEXT("a name of theirs is not given, and what is made under it is made elsewhere"),
					Level->AddStyle(TEXT("DS_Theirs"))->GetPackage() == GetTransientPackage() && Problems.Num() == 1);
				Level.Reset();
				TestTrue(TEXT("its own is gone, the saved one's file too"), !Mine.IsValid() && !MineSaved.IsValid() && !IFileManager::Get().FileExists(*MineFile));
				TestEqual(TEXT("what is gone of theirs"), Theirs.Missing(), FString());
				TestTrue(FString::Printf(TEXT("nothing else went wrong (%s)"), *FString::Join(Problems, TEXT("; "))), Problems.Num() == 1);
			}
			TestEqual(TEXT("what is left in memory and on disk once theirs is cleaned up too"), FString::Join(FindContents(Folder, false), TEXT(", ")), FString());
		}

		// A file of its own that has been changed since, and one that came to be where it was to save: both stay.
		{
			const FString Folder = Registry->AddFolder();
			{
				const FString Directory = DirectoryOf(Folder);
				TArray<FString> Problems;
				FStrangers Theirs(*this, Folder);
				TUniquePtr<FTestLevel> Level = MakeUnique<FTestLevel>(*this, Folder, &Problems);
				if (!TestTrue(TEXT("in a new folder it begins"), Level->HasBegun() && Problems.IsEmpty()))
				{
					return Stop(Folder, Problems, MoveTemp(Level));
				}
				const FString Path = Level->Save(*Level->AddStyle(TEXT("DS_Changed")));
				UDreamSkyStyle* Other = Level->AddStyle(TEXT("DS_Other"));
				// (Else the engine itself would not save it once there is a file: it would take it for not all loaded.)
				Other->GetPackage()->MarkAsFullyLoaded();
				const bool bMade = Theirs.AddText(TEXT("DS_Other.uasset"));
				if (!bMade || !TestFalse(TEXT("its own is saved"), Path.IsEmpty())
					|| !OnlyThese(Folder, &Theirs, { Folder + TEXT("DS_Changed"), Folder + TEXT("DS_Other") }, { Path }))
				{
					return Stop(Folder, Problems, MoveTemp(Level));
				}
				TestTrue(TEXT("a file that is there is not written over"), Level->Save(*Other).IsEmpty() && Problems.Num() == 1 && Theirs.Missing().IsEmpty());

				// (Whole is the one that would be deleted, but for what is wrong each time.)
				const FWrittenFile Whole{ Path, FMD5Hash::HashFile(*Path) };
				TestTrue(TEXT("a file that was never written whole is left"), !DeleteWritten(FWrittenFile{ Path }, Directory).IsEmpty());
				TestTrue(TEXT("a file that is not in the test's directory is left"), !DeleteWritten(Whole, DirectoryOf(NewFolder())).IsEmpty());
				TestTrue(TEXT("a file further down, from a directory that is no test's, is left"), !DeleteWritten(Whole, FPaths::GetPath(Directory)).IsEmpty());
				TArray<uint8> Bytes;
				const bool bChanged = FFileHelper::LoadFileToArray(Bytes, *Path) && Bytes.Add(0) > 0 && FFileHelper::SaveArrayToFile(Bytes, *Path);
				const FWrittenFile Changed{ Path, FMD5Hash::HashFile(*Path) };
				TestTrue(TEXT("a file that has been changed is left"), bChanged && Changed.Hash.IsValid() && Changed.Hash != Whole.Hash && !DeleteWritten(Whole, Directory).IsEmpty());
				Level.Reset();
				TestTrue(FString::Printf(TEXT("the changed file is left, and told of (%s)"), *FString::Join(Problems, TEXT("; "))),
					Problems.Num() == 2 && Problems[1].Contains(Path) && IFileManager::Get().FileExists(*Path) && FMD5Hash::HashFile(*Path) == Changed.Hash);
				TestEqual(TEXT("what is gone of theirs"), Theirs.Missing(), FString());
				TestEqual(TEXT("why the changed file could not be cleaned up, as it is now"), DeleteWritten(Changed, Directory), FString());
				DeleteIfEmpty(Directory);
				TestEqual(TEXT("what is gone of theirs with the directory not empty"), Theirs.Missing(), FString());
			}
			TestEqual(TEXT("what is left in memory and on disk once both are cleaned up"), FString::Join(FindContents(Folder, false), TEXT(", ")), FString());
		}

		// With nothing in the way, nothing is left. A level opened since is not the test's, and stays.
		{
			const FString Folder = Registry->AddFolder();
			TArray<FString> Problems;
			TUniquePtr<FTestLevel> Level = MakeUnique<FTestLevel>(*this, Folder, &Problems);
			if (!TestTrue(TEXT("in a new folder it begins"), Level->HasBegun() && Problems.IsEmpty()))
			{
				return Stop(Folder, Problems, MoveTemp(Level));
			}
			Level->AddStyle(TEXT("DS_Unsaved"));
			const FString Path = Level->Save(*Level->AddStyle(TEXT("DS_Saved")));
			const TWeakObjectPtr<UWorld> Opened = FAutomationEditorCommonUtils::CreateNewMap();
			if (!TestFalse(TEXT("its own is saved"), Path.IsEmpty())
				|| !OnlyThese(Folder, nullptr, { Folder + TEXT("DS_Unsaved"), Folder + TEXT("DS_Saved") }, { Path }))
			{
				return Stop(Folder, Problems, MoveTemp(Level));
			}
			Level.Reset();
			TestTrue(TEXT("a level opened since is left open"), Opened.IsValid() && EditedWorld() == Opened.Get());
			TestEqual(TEXT("what went wrong"), FString::Join(Problems, TEXT("; ")), FString());
			TestEqual(TEXT("what is left in memory and on disk"), FString::Join(FindContents(Folder, false), TEXT(", ")), FString());
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningCatalogTest, "DreamWorld.Tuning.Catalog", Flags)
	bool FDreamTuningCatalogTest::RunTest(const FString& Parameters)
	{
		const UClass* Style = UDreamSkyStyle::StaticClass();
		const TArray<FCard>& Cards = GetCards();

		// Every setting of the style is on one card, once.
		for (const FString& Fault : FindFaults(Cards, Style))
		{
			AddError(Fault);
		}
		int32 Settings = 0;
		TMap<ELayer, int32> ByLayer;
		for (const FCard& Card : Cards)
		{
			for (const FPart& Part : Card.Parts)
			{
				const int32 Count = Part.All().Num();
				Settings += Count;
				ByLayer.FindOrAdd(Part.bOverrides ? ELayer(255) : Part.Layer) += Count;
			}
		}
		TestEqual(TEXT("the lens' cards"), int32(Algo::CountIf(Cards, [](const FCard& Card) { return Card.Category == ECategory::Lens; })), 9);
		const TArray<FName> Unconnected = FindUnconnected(Cards, Style);
		AddInfo(FString::Printf(TEXT("connected: %d settings on %d cards (style %d, project %d, level %d, the level's overrides %d); not connected: %s"),
			Settings, Cards.Num(), ByLayer.FindRef(ELayer::Style), ByLayer.FindRef(ELayer::Project), ByLayer.FindRef(ELayer::Level), ByLayer.FindRef(ELayer(255)),
			*FString::JoinBy(Unconnected, TEXT(" "), [](const FName& Name) { return Name.ToString(); })));
		TestTrue(TEXT("every setting of the style is connected"), Unconnected.IsEmpty());
		// And every setting of the project's and the level's some card shows, but those left off on purpose.
		for (const FString& Fault : FindUncovered(Cards))
		{
			AddError(Fault);
		}
		for (const FString& Off : GetNotOnPanel())
		{
			FString Owner, Path;
			Off.Split(TEXT(":"), &Owner, &Path);
			const bool bShown = Cards.ContainsByPredicate([&](const FCard& Each)
			{
				return Each.Parts.ContainsByPredicate([&](const FPart& Part)
				{
					const UClass* Class = Part.Layer == ELayer::Style ? nullptr : Part.OwnerClass();
					return Class && Class->GetName() == Owner && FindByPath(Class, Path) && Part.All().ContainsByPredicate([&](const FName& Name) { return Part.PathOf(Name) == Path; });
				});
			});
			const UClass* Class = nullptr;
			for (const FCard& Each : Cards)
			{
				for (const FPart& Part : Each.Parts)
				{
					const UClass* PartClass = Part.Layer == ELayer::Style ? nullptr : Part.OwnerClass();
					Class = PartClass && PartClass->GetName() == Owner ? PartClass : Class;
				}
			}
			TestTrue(FString::Printf(TEXT("%s, left off, is a setting of a class some card shows"), *Off), Class && FindByPath(Class, Path) && IsEditable(*FindByPath(Class, Path)));
			TestFalse(FString::Printf(TEXT("%s, left off, is on no card"), *Off), bShown);
		}

		TestEqual(TEXT("the categories"), int32(ECategory::Count), 15);
		const TSet<ECategory> Connected = { ECategory::Directing, ECategory::Moments, ECategory::Time, ECategory::Sky, ECategory::Clouds, ECategory::Weather, ECategory::Fog, ECategory::Optics, ECategory::Lens,
			ECategory::NightSky, ECategory::Wind, ECategory::Ground, ECategory::Sound, ECategory::Quality };
		for (int32 Index = 0; Index < int32(ECategory::Count); ++Index)
		{
			const ECategory Category = ECategory(Index);
			TestFalse(FString::Printf(TEXT("category %d has a name"), Index), CategoryName(Category).IsEmpty());
			TestEqual(FString::Printf(TEXT("category %d is connected"), Index), IsConnected(Category), Connected.Contains(Category));
		}

		// Each way of getting it wrong is found, and as what it is.
		auto Finds = [this, &Cards, Style](const TCHAR* What, const TCHAR* Fault, TFunctionRef<void(TArray<FCard>&)> Break)
		{
			TArray<FCard> Broken = Cards;
			Break(Broken);
			const TArray<FString> Faults = FindFaults(Broken, Style);
			TestTrue(FString::Printf(TEXT("%s: \"%s\" is found (%s)"), What, Fault, *FString::Join(Faults, TEXT("; "))), Faults.Contains(Fault));
		};
		auto Card = [](TArray<FCard>& C, const TCHAR* Member) -> FCard&
		{
			return *C.FindByPredicate([Member](const FCard& Each) { return Each.Member == FName(Member); });
		};
		Finds(TEXT("a setting left out"), TEXT("LensFlare.Halo is not sorted"), [&Card](TArray<FCard>& C) { Card(C, TEXT("LensFlare")).Parts[0].Advanced.Remove(FName(TEXT("Halo"))); });
		Finds(TEXT("a setting twice"), TEXT("LensFlare.Intensity is on its card twice"), [&Card](TArray<FCard>& C) { Card(C, TEXT("LensFlare")).Parts[0].Advanced.Add(FName(TEXT("Intensity"))); });
		Finds(TEXT("a wrong name"), TEXT("LensFlare.Glow is no setting"), [&Card](TArray<FCard>& C) { Card(C, TEXT("LensFlare")).Parts[0].Common.Add(FName(TEXT("Glow"))); });
		Finds(TEXT("a card left out"), TEXT("ScreenFrost has no card"), [](TArray<FCard>& C)
		{
			C.RemoveAll([](const FCard& Each) { return Each.Member == FName(TEXT("ScreenFrost")); });
		});
		Finds(TEXT("light pillars left out"), TEXT("LightPillars has no card"), [](TArray<FCard>& C)
		{
			C.RemoveAll([](const FCard& Each) { return Each.Member == FName(TEXT("LightPillars")); });
		});
		Finds(TEXT("a setting of the style's own left out"), TEXT("MoonFace has no card"), [&Card](TArray<FCard>& C) { Card(C, TEXT("Moon")).Parts[0].Advanced.Remove(FName(TEXT("MoonFace"))); });
		Finds(TEXT("a setting of the style's own on two cards"), TEXT("FogDensity is on two cards"), [&Card](TArray<FCard>& C) { Card(C, TEXT("Dome")).Parts[0].Advanced.Add(FName(TEXT("FogDensity"))); });
		Finds(TEXT("a card twice"), TEXT("LensFlare has two cards"), [&Card](TArray<FCard>& C) { const FCard First = Card(C, TEXT("LensFlare")); C.Add(First); });
		Finds(TEXT("a card of nothing"), TEXT("LensGlow is no struct of the style"), [&Card](TArray<FCard>& C) { Card(C, TEXT("LensFlare")).Parts[0].Struct = TEXT("LensGlow"); });
		Finds(TEXT("a wrong switch"), TEXT("LensDirt.Intensity does not turn its effect on, or is not among its common settings"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("LensDirt")).Switch = TEXT("Intensity");
		});
		Finds(TEXT("a wrong setting of the sky"), TEXT("DreamSky:Clock.DayLength is no setting"), [&Card](TArray<FCard>& C) { Card(C, TEXT("Clock")).Parts[1].Common.Add(FName(TEXT("DayLength"))); });
		Finds(TEXT("a wrong settings class"), TEXT("AtmosphereLights: /Script/DreamAtmosphere.NoSuchSettings is no settings class"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("AtmosphereLights")).Parts[0].Settings = TEXT("/Script/DreamAtmosphere.NoSuchSettings");
		});
		Finds(TEXT("an override with no switch"), TEXT("DreamSky:CloudOverrides.bOverride_Coverage has no switch of its own"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("Clouds")).Parts[1].Common.Add(FName(TEXT("bOverride_Coverage")));
		});
		Finds(TEXT("looks without their menu"), TEXT("CloudLook has a Cloud Look menu only with settings of a look"), [&Card](TArray<FCard>& C) { Card(C, TEXT("CloudLook")).bLookMenu = false; });
		Finds(TEXT("a wrong actor"), TEXT("LevelWind: /Script/DreamWind.NoSuchActor is no settings class"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("LevelWind")).Parts[0].Actor = TEXT("/Script/DreamWind.NoSuchActor");
		});
		auto Uncovers = [this, &Cards](const TCHAR* What, const TCHAR* Fault, TFunctionRef<void(TArray<FCard>&)> Break)
		{
			TArray<FCard> Broken = Cards;
			Break(Broken);
			const TArray<FString> Faults = FindUncovered(Broken);
			TestTrue(FString::Printf(TEXT("%s: \"%s\" is found (%s)"), What, Fault, *FString::Join(Faults, TEXT("; "))), Faults.Contains(Fault));
		};
		Uncovers(TEXT("a project's setting left out"), TEXT("DreamWeatherAudioSettings:MaxThunders is on no card"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("Thunder")).Parts[0].Advanced.Remove(FName(TEXT("MaxThunders")));
		});
		Uncovers(TEXT("a setting of a project's struct left out"), TEXT("DreamSurfaceSettings:Grip.Hail is on no card"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("Grip")).Parts[0].Advanced.Remove(FName(TEXT("Hail")));
		});
		Uncovers(TEXT("a project's struct left out"), TEXT("DreamSurfaceSettings:Grip is on no card"), [](TArray<FCard>& C)
		{
			C.RemoveAll([](const FCard& Each) { return Each.Member == FName(TEXT("Grip")); });
		});
		Uncovers(TEXT("a setting of a level's actor left out"), TEXT("DreamWindGlobal:BlendTime is on no card"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("LevelWind")).Parts[1].Advanced.Remove(FName(TEXT("BlendTime")));
		});
		Uncovers(TEXT("a setting of the sky left out"), TEXT("DreamSky:bRealTimeSkyCapture is on no card"), [&Card](TArray<FCard>& C)
		{
			Card(C, TEXT("SkyTables")).Parts[0].Common.Remove(FName(TEXT("bRealTimeSkyCapture")));
		});

		// What is kept where: each card's tags, and the stars' keys of each place.
		TestTrue(TEXT("the lens' are the style's alone"), CardOf(TEXT("LensFlare")).GetLayers() == TArray<ELayer>{ ELayer::Style });
		TestTrue(TEXT("the clock is the level's"), CardOf(TEXT("Clock")).GetLayers() == TArray<ELayer>{ ELayer::Level });
		TestTrue(TEXT("the sun is the style's, with the level's overrides"), CardOf(TEXT("Sun")).GetLayers() == TArray<ELayer>{ ELayer::Style } && CardOf(TEXT("Sun")).HasOverrides());
		TestTrue(TEXT("the fog by the weather is the style's and the project's"), CardOf(TEXT("WeatherFog")).GetLayers() == (TArray<ELayer>{ ELayer::Style, ELayer::Project }));
		TestEqual(TEXT("a style's star"), CardOf(TEXT("LensFlare")).Parts[0].KeyOf(TEXT("Intensity")), FString(TEXT("LensFlare.Intensity")));
		TestEqual(TEXT("a sky's star"), CardOf(TEXT("Celestial")).Parts[0].KeyOf(TEXT("Latitude")), FString(TEXT("DreamSky:Clock.Celestial.Latitude")));
		TestEqual(TEXT("a project's star"), CardOf(TEXT("AtmosphereLights")).Parts[0].KeyOf(TEXT("SunIlluminance")), FString(TEXT("DreamAtmosphereSettings:SunIlluminance")));
		TestTrue(TEXT("the level's wind is the level's"), CardOf(TEXT("LevelWind")).GetLayers() == TArray<ELayer>{ ELayer::Level });
		TestEqual(TEXT("a level actor's star"), CardOf(TEXT("LevelWind")).Parts[0].KeyOf(TEXT("Speed")), FString(TEXT("DreamWindGlobal:Wind.Speed")));
		TestEqual(TEXT("a project struct's star"), CardOf(TEXT("Grip")).Parts[0].KeyOf(TEXT("Ice")), FString(TEXT("DreamSurfaceSettings:Grip.Ice")));
		for (const FCard& Each : Cards)
		{
			for (const FPart& Part : Each.Parts)
			{
				if (Part.bOverrides)
				{
					TestTrue(FString::Printf(TEXT("%s: the overrides are the level's"), *Each.Member.ToString()), Part.Layer == ELayer::Level);
				}
			}
		}

		// The variables that can be in their way: all of them, and each one's default leaves the settings alone.
		TSet<FString> Listed;
		for (const FCard& Each : Cards)
		{
			for (const FVariable& Variable : Each.Variables)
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
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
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
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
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
		UPackage* Renamed = Scene.AddPackage(TEXT("DS_FlareRenamed"));
		if (Renamed == GetTransientPackage())
		{
			return false;
		}
		Style->Rename(TEXT("DS_FlareRenamed"), Renamed, REN_DontCreateRedirectors);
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
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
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
		const FString First = Scene.NewName(TEXT("DS_First"));
		const FOutcome Made = Scene.CopyStyle(Model, First);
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
		UPackage* PaintingPackage = Scene.AddPackage(TEXT("Painting"));
		if (PaintingPackage == GetTransientPackage())
		{
			return false;
		}
		UDreamCloudPainting* Painting = NewObject<UDreamCloudPainting>(PaintingPackage, TEXT("Painting"), RF_Public | RF_Standalone);
		Scene.Own(Painting);
		const FString PaintingName = PaintingPackage->GetName();
		Refused = Model.CopyStyle(Model.GetTarget(), PaintingName);
		TestTrue(TEXT("refused, taken by something else that the asset registry was not told of"), !Refused.bOk && IsValid(Painting) && Painting->GetPackage()->GetName() == PaintingName);
		UDreamSkyStyle* Saved = Scene.AddStyle(TEXT("DS_Saved"));
		const FString SavedName = Saved->GetPackage()->GetName();
		const FString SavedFile = Scene.Save(*Saved);
		if (!TestFalse(TEXT("one is saved, to be on disk"), SavedFile.IsEmpty()))
		{
			return false;
		}
		FTestLevel::Discard(*Saved, true);
		Saved = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const FMD5Hash SavedHash = FMD5Hash::HashFile(*SavedFile);
		// (Saved as a test saves, the asset registry is not told of it: in this frame it is on disk alone.)
		auto Registered = [](const FString& Package)
		{
			TArray<FAssetData> Assets;
			IAssetRegistry::GetChecked().GetAssetsByPackageName(FName(*Package), Assets);
			return !Assets.IsEmpty();
		};
		TestTrue(TEXT("it is only on disk"), SavedHash.IsValid() && !FindPackage(nullptr, *SavedName) && !Registered(SavedName));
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
		TestTrue(TEXT("and are copied"), Scene.CopyStyle(Model, Scene.NewName(TEXT("DS_FromDefaults"))).bOk);
		const UDreamSkyStyle* FromDefaults = Sky->Style;
		TestTrue(TEXT("to an asset that is no class default"), FromDefaults && FromDefaults->IsAsset() && !FromDefaults->IsTemplate() && Model.CanEdit());
		TestEqual(TEXT("what differs in it"), FromDefaults ? Differences(*FromDefaults, *GetDefault<UDreamSkyStyle>()) : FString(TEXT("(none)")), FString());
		TestEqual(TEXT("what differs in the class defaults"), Differences(*GetDefault<UDreamSkyStyle>(), *DefaultsBefore), FString());
		const FString TooLate = Scene.NewName(TEXT("DS_TooLate"));
		TestTrue(TEXT("what the panel showed before is not copied when that has changed"),
			!TooLate.IsEmpty() && !Model.CopyStyle(OfDefaults, TooLate).bOk && !FindPackage(nullptr, *TooLate) && Sky->Style == FromDefaults);
		GEditor->UndoTransaction();
		TestTrue(TEXT("undone: no style again"), !Sky->Style && Model.GetLock() == ELock::Defaults);

		// A style nothing would save.
		FTestLevel::Use(*Sky, NewObject<UDreamSkyStyle>(GetTransientPackage()));
		TestTrue(TEXT("a style that is no asset is read-only"), Model.GetLock() == ELock::NotAnAsset && !Model.SetOn(Model.GetTarget(), Dirt, true));
		TestTrue(TEXT("and can be copied to one"), Scene.CopyStyle(Model, Scene.NewName(TEXT("DS_FromTransient"))).bOk && Sky->Style->IsAsset()
			&& !Sky->Style->HasAnyFlags(RF_Transient) && Model.CanEdit());

		// A name taken in the asset registry alone: told of a saved style that is then out of memory, and its file deleted,
		// in this frame (before the registry hears of the file going).
		UDreamSkyStyle* Told = Scene.AddStyle(TEXT("DS_OnlyRegistered"));
		const FString ToldName = Told->GetPackage()->GetName();
		const FString ToldFile = Scene.Save(*Told);
		if (!TestFalse(TEXT("one more is saved"), ToldFile.IsEmpty()))
		{
			return false;
		}
		IAssetRegistry::GetChecked().AssetsSaved({ FAssetData(Told) });
		FTestLevel::Discard(*Told, true);
		Told = nullptr;
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const bool bToldDeleted = Scene.DeleteOwnFile(ToldFile);
		TestTrue(TEXT("it is only in the asset registry"), bToldDeleted && Registered(ToldName) && !FindPackage(nullptr, *ToldName) && !FPackageName::DoesPackageExist(ToldName));
		Refused = Model.CopyStyle(Model.GetTarget(), ToldName);
		TestTrue(FString::Printf(TEXT("refused, taken in the asset registry alone: %s"), *Refused.Message.ToString()), !Refused.bOk && !FindPackage(nullptr, *ToldName));

		// A name taken by an object that is no asset: in memory alone, and the asset registry knows nothing of it.
		UPackage* Plain = Scene.AddPackage(TEXT("DS_TakenPlain"));
		if (Plain == GetTransientPackage())
		{
			return false;
		}
		const FString PlainName = Plain->GetName();
		const TStrongObjectPtr<UDreamCloudPainting> NoAsset(NewObject<UDreamCloudPainting>(Plain, TEXT("Something")));
		TestTrue(TEXT("an object that is no asset, in memory alone"), !NoAsset->IsAsset() && !Registered(PlainName) && !FPackageName::DoesPackageExist(PlainName));
		Refused = Model.CopyStyle(Model.GetTarget(), PlainName);
		TestTrue(FString::Printf(TEXT("refused, taken by an object that is no asset: %s"), *Refused.Message.ToString()),
			!Refused.bOk && !FindObject<UDreamSkyStyle>(Plain, *FPackageName::GetShortName(PlainName)));
		PluginUnchanged(TEXT("at the end"));
		return true;
	}

	// Styles saved in files, renamed and deleted as the content browser does it, through the asset tools (which save what
	// they rename themselves: that file is listed before it is written). What the asset registry does about it is looked
	// at as in DreamWorld.Tuning.OwnAssets.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningSavedStylesTest, "DreamWorld.Tuning.SavedStyles", Flags)
	bool FDreamTuningSavedStylesTest::RunTest(const FString& Parameters)
	{
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		const bool bWasScanning = AssetRegistry.IsLoadingAssets();
		if (bWasScanning)
		{
			AssetRegistry.WaitForCompletion();
		}
		if (!TestTrue(FString::Printf(TEXT("the registry knows all of the project (its first scan waited for: %d)"), int32(bWasScanning)),
			!AssetRegistry.IsLoadingAssets() && AssetRegistry.IsSearchAllAssets()))
		{
			return false;
		}
		const TSharedRef<FRegistryCheck> Registry = MakeShared<FRegistryCheck>();
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Registry] { return Registry->Update(*this); }));
		if (!TestTrue(TEXT("the registry's warnings and errors are listened to, and its directory watched"), Registry->IsWatching()))
		{
			return false;
		}
		FTestLevel Scene(*this, Registry->AddFolder());
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Used = Scene.AddStyle(TEXT("DS_Used"));
		UDreamSkyStyle* Spare = Scene.AddStyle(TEXT("DS_Spare"));
		const FString UsedFile = Scene.Save(*Used);
		const FString SpareFile = Scene.Save(*Spare);
		if (!TestTrue(TEXT("both are saved"), !UsedFile.IsEmpty() && !SpareFile.IsEmpty()))
		{
			return false;
		}

		// What the editor hears of the two files, before anything is renamed or deleted: else the asset registry, told of a
		// deletion first, would take their coming for news later, and warn. (This watch is told after the registry's.)
		Registry->AddFiles({ UsedFile, SpareFile });
		IDirectoryWatcher* Watcher = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")).Get();
		auto HeardBoth = [&Registry, &UsedFile, &SpareFile] { return Registry->HasHeard(UsedFile, TEXT("added")) && Registry->HasHeard(SpareFile, TEXT("added")); };
		const double Until = FPlatformTime::Seconds() + 5.0;
		double QuietSince = FPlatformTime::Seconds();
		for (int32 Heard = Registry->HeardInAll(); Watcher && FPlatformTime::Seconds() < Until; FPlatformProcess::Sleep(0.05f))
		{
			Watcher->Tick(-1.0f);
			if (Registry->HeardInAll() != Heard)
			{
				Heard = Registry->HeardInAll();
				QuietSince = FPlatformTime::Seconds();
			}
			if (HeardBoth() && FPlatformTime::Seconds() - QuietSince >= 0.5)
			{
				break;
			}
		}
		TArray<FAssetData> UsedData;
		TArray<FAssetData> SpareData;
		AssetRegistry.GetAssetsByPackageName(Used->GetPackage()->GetFName(), UsedData);
		AssetRegistry.GetAssetsByPackageName(Spare->GetPackage()->GetFName(), SpareData);
		if (!TestTrue(TEXT("the editor has heard both files come, then nothing more for half a second, and the registry has them"),
			HeardBoth() && FPlatformTime::Seconds() - QuietSince >= 0.5 && !UsedData.IsEmpty() && !SpareData.IsEmpty()))
		{
			return false;
		}
		FTestLevel::Use(*Sky, Used);
		FModel Model(Scene.Settings.Get());
		const FString SparePath = Spare->GetPathName();
		Scene.Settings->FlarePresets.Add(SparePath, EDreamSkyLensFlarePreset::Anamorphic);

		// Renamed (one no level refers to, so no level is saved with it): saved under its new name, and the preset it had
		// goes with it. Its old file is gone, or is a redirector to the new name: one of them, either is all right.
		const FString NewPackage = Scene.NewName(TEXT("DS_SpareRenamed"));
		const FString NewFile = NewPackage.IsEmpty() ? FString() : AssetFileOf(NewPackage);
		if (NewPackage.IsEmpty() || !Scene.ExpectFile(NewFile))
		{
			return false;
		}
		Registry->AddFiles({ NewFile });
		IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		const bool bRenamed = Tools.RenameAssets({ FAssetRenameData(Spare, FPackageName::GetLongPackagePath(NewPackage), FPackageName::GetShortName(NewPackage)) });
		const bool bNewFile = Scene.TakeHash(NewFile);
		TestTrue(TEXT("renamed, and saved under its new name"), bRenamed && Spare->GetPackage()->GetName() == NewPackage && bNewFile);
		const UObjectRedirector* Redirector = FindObject<UObjectRedirector>(nullptr, *SparePath);
		const bool bOldGone = !IFileManager::Get().FileExists(*SpareFile);
		const bool bOldRedirects = !bOldGone && Redirector && Redirector->DestinationObject == Spare && Scene.TakeHashAgain(SpareFile);
		if (Redirector && Redirector->IsAsset())
		{
			Scene.Own(const_cast<UObjectRedirector*>(Redirector));
		}
		AddInfo(FString::Printf(TEXT("the old file after the rename: %s"), bOldGone ? TEXT("gone") : bOldRedirects ? TEXT("a redirector to the new name") : TEXT("something else")));
		TestTrue(TEXT("its old file is gone, or is a redirector to the new name"), bOldGone || bOldRedirects);
		TestTrue(TEXT("its preset went with it"), !Scene.Settings->FlarePresets.Contains(SparePath)
			&& Scene.Settings->FlarePresets.FindRef(Spare->GetPathName()) == EDreamSkyLensFlarePreset::Anamorphic);
		TestTrue(TEXT("the sky's own style is still the one edited"), Model.GetStyle() == Used && Model.CanEdit());

		// Deleted, the one the sky has: its file goes, the sky has no style, and the panel shows the read-only class defaults.
		// The preset it had goes from the settings too; the renamed one's stays.
		const FString UsedPath = Used->GetPathName();
		const FString RenamedPath = Spare->GetPathName();
		const FString TestFolder = FPackageName::GetLongPackagePath(Used->GetPackage()->GetName()) + TEXT("/");
		Scene.Settings->FlarePresets.Add(UsedPath, EDreamSkyLensFlarePreset::Stylized);
		const FTarget Before = Model.GetTarget();
		TestEqual(TEXT("the sky's style deleted"), ObjectTools::ForceDeleteObjects({ Used }, false), 1);
		TestFalse(TEXT("its file is gone"), IFileManager::Get().FileExists(*UsedFile));
		TestFalse(TEXT("nothing is done with what the panel showed"), Model.SetOn(Before, CardOf(TEXT("LensDirt")), true));
		TestTrue(TEXT("the class defaults are shown, read-only"), !Sky->Style && Model.GetLock() == ELock::Defaults);
		TestFalse(TEXT("the deleted style's preset is gone from the settings"), Scene.Settings->FlarePresets.Contains(UsedPath));
		TestTrue(TEXT("the renamed one's is still there"), Scene.Settings->FlarePresets.FindRef(RenamedPath) == EDreamSkyLensFlarePreset::Anamorphic);
		TArray<FString> UsersPresets;
		GetDefault<UDreamTuningSettings>()->FlarePresets.GetKeys(UsersPresets);
		TestFalse(TEXT("nothing of the test's is in its user's own settings"), UsersPresets.ContainsByPredicate([&TestFolder](const FString& Path) { return Path.StartsWith(TestFolder); }));
		return true;
	}

	// A sky made from a blueprint of it: found like any, and the style its blueprint gives it is what is edited.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningBlueprintSkyTest, "DreamWorld.Tuning.BlueprintSky", Flags)
	bool FDreamTuningBlueprintSkyTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_FromBlueprint"));
		// (In memory alone, in no one's folder.)
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("BP_DreamWorldPanelTestSky"));
		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(ADreamSky::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal);
		UClass* SkyClass = Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
		if (!TestTrue(TEXT("a blueprint of the sky"), SkyClass && SkyClass->IsChildOf(ADreamSky::StaticClass())))
		{
			return false;
		}
		// The blueprint's default as one sets it in its editor: on its class defaults, then compiled. (What a new one copies
		// from them is the list of what differs from the native class, made when compiling: set after, it is not copied.)
		CastChecked<ADreamSky>(SkyClass->GetDefaultObject())->Style = Style;
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		SkyClass = Blueprint->GeneratedClass.Get();
		ADreamSky* Defaults = SkyClass ? Cast<ADreamSky>(SkyClass->GetDefaultObject()) : nullptr;
		if (!TestTrue(TEXT("compiled, the blueprint's style is its default"), Defaults && Defaults->Style == Style))
		{
			return false;
		}
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags |= RF_Transactional;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ADreamSky* Sky = GEditor->GetEditorWorldContext().World()->SpawnActor<ADreamSky>(SkyClass, FTransform::Identity, Spawn);
		AddInfo(FString::Printf(TEXT("spawned %d, of the blueprint %d, its style %s"), Sky != nullptr, Sky && Sky->GetClass() == SkyClass, Sky ? *GetNameSafe(Sky->Style) : TEXT("-")));
		if (!TestTrue(TEXT("one of it in the level, with the blueprint's style"), Sky && Sky->GetClass() == SkyClass && Sky->Style == Style))
		{
			return false;
		}
		Sky->RefreshOverrides();
		FModel Model(Scene.Settings.Get());
		TestTrue(TEXT("it is the sky, and the panel works on its style"), Model.GetSkies() == TArray<ADreamSky*>{ Sky } && Model.GetSky() == Sky && Model.GetStyle() == Style && Model.CanEdit());
		const FCard& Dirt = CardOf(TEXT("LensDirt"));
		TestTrue(TEXT("a switch changes the style"), Model.SetOn(Model.GetTarget(), Dirt, true) && Style->LensDirt.bEnabled);
		TestTrue(TEXT("and nothing else: the blueprint's sky and the one in the level still have that style"), Defaults->Style == Style && Sky->Style == Style);
		GEditor->UndoTransaction();
		TestFalse(TEXT("undone"), Style->LensDirt.bEnabled);
		Blueprint->ClearFlags(RF_Public | RF_Standalone);
		Blueprint->MarkAsGarbage();
		return true;
	}

	// A level whose actors are each kept in a package of their own: a change to its sky is told of as not saved, though
	// the level's own package does not change.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningExternalActorsTest, "DreamWorld.Tuning.ExternalActors", Flags)
	bool FDreamTuningExternalActorsTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ULevel* Level = GEditor->GetEditorWorldContext().World()->PersistentLevel;
		Level->SetUseExternalActors(true);
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_External"));
		FTestLevel::Use(*Sky, Style);
		if (!Sky || !Level->IsUsingExternalActors() || !Sky->IsPackageExternal() || Sky->GetPackage() == Level->GetPackage())
		{
			// (Not every level can be made so here: then this is not tested, and says so.)
			AddWarning(TEXT("not tested: the sky could not be put in a package of its own in this level"));
			return true;
		}
		FModel Model(Scene.Settings.Get());
		Level->GetPackage()->SetDirtyFlag(false);
		Sky->GetPackage()->SetDirtyFlag(false);
		Style->GetPackage()->SetDirtyFlag(false);
		TestFalse(TEXT("nothing is unsaved at first"), Model.IsSkyUnsaved() || Model.IsStyleUnsaved());
		TestTrue(TEXT("a switch changes the style, and it is not saved"), Model.SetOn(Model.GetTarget(), CardOf(TEXT("LensDirt")), true) && Model.IsStyleUnsaved());
		Sky->Modify();
		TestTrue(TEXT("a change to the sky is told of, though the level's own package has not changed"), Model.IsSkyUnsaved() && !Level->GetPackage()->IsDirty());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningClosedTest, "DreamWorld.Tuning.UndoWhenClosed", Flags)
	bool FDreamTuningClosedTest::RunTest(const FString& Parameters)
	{
		// A copy undone and redone with the panel closed since: what the sky shows follows the style it has.
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Closed"));
		FTestLevel::Use(*Sky, Style);
		FTestLevel::Override(*Sky);
		{
			FModel Model(Scene.Settings.Get());
			TestTrue(TEXT("copied"), Scene.CopyStyle(Model, Scene.NewName(TEXT("DS_ClosedCopy"))).bOk);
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
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		const FCard& Dirt = CardOf(TEXT("LensDirt"));

		TestTrue(TEXT("no sky: nothing to edit, nothing shown"), Model->GetLock() == ELock::NoSky && !Model->GetStyle() && !Panel->FindView(TEXT("LensDirt")) && !Panel->IsEditingEnabled());
		const FString OfNone = Scene.NewName(TEXT("DS_None"));
		TestTrue(TEXT("no sky: nothing is on, turned on or copied"), !Model->IsOn(Dirt).IsSet() && !Model->SetOn(Model->GetTarget(), Dirt, true)
			&& !OfNone.IsEmpty() && !Model->CopyStyle(Model->GetTarget(), OfNone).bOk && !FindPackage(nullptr, *OfNone));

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
		UPackage* Renamed = Scene.AddPackage(TEXT("DS_Renamed"));
		if (Renamed == GetTransientPackage())
		{
			return false;
		}
		StyleA->Rename(TEXT("DS_Renamed"), Renamed, REN_DontCreateRedirectors);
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
		Scene.NewLevel();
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
		const FString WhilePlaying = Scene.NewName(TEXT("DS_Playing"));
		TestTrue(TEXT("playing: no copy"), !WhilePlaying.IsEmpty() && !Told.CopyStyle(Told.GetTarget(), WhilePlaying).bOk && !FindPackage(nullptr, *WhilePlaying));
		Told.AllowEditingWhilePlaying();
		TestTrue(TEXT("allowed: it can be edited, still not copied"), Told.CanEdit() && Told.SetOn(Told.GetTarget(), Dirt, true) && StyleC->LensDirt.bEnabled
			&& !Told.CopyStyle(Told.GetTarget(), WhilePlaying).bOk);
		FTestLevel::Use(*C, nullptr);
		TestTrue(TEXT("allowed: what is read-only anyway stays so"), Told.GetLock() == ELock::Defaults);
		return true;
	}

	// What the menus' entries do, with the panel and after it. (A check of how they are now. It does not show that what
	// reaches into a panel that is gone goes wrong: that need not be seen.)
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningMenusTest, "DreamWorld.Tuning.Menus", Flags)
	bool FDreamTuningMenusTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		AddExpectedMessage(TEXT("more than one Dream Sky"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		ADreamSky* A = Scene.AddSky();
		ADreamSky* B = Scene.AddSky();
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		TSharedPtr<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		const FUIAction SkyA = Panel->MakeSkyAction(A);
		const FUIAction SkyB = Panel->MakeSkyAction(B);
		const FUIAction Lens = Panel->MakeCategoryAction(ECategory::Lens);
		const FUIAction Wind = Panel->MakeCategoryAction(ECategory::Wind);
		auto Checked = [](const FUIAction& Action) { return Action.GetCheckState() == ECheckBoxState::Checked; };

		TestTrue(TEXT("another sky is chosen, and checked"), SkyB.Execute() && Model->GetSky() == B && Panel->GetTarget().Sky == B && Checked(SkyB) && !Checked(SkyA));
		TestTrue(TEXT("then the first again"), SkyA.Execute() && Model->GetSky() == A && Panel->GetTarget().Sky == A && Checked(SkyA) && !Checked(SkyB));
		TestTrue(TEXT("a category is shown, and checked"), Wind.Execute() && Panel->GetCategory() == ECategory::Wind && Checked(Wind) && !Checked(Lens));
		TestTrue(TEXT("then another"), Lens.Execute() && Panel->GetCategory() == ECategory::Lens && Checked(Lens) && !Checked(Wind));
		FFilter Filter;
		Filter.Search = TEXT("dirt");
		Panel->SetFilter(Filter);
		TestTrue(TEXT("while a filter is on none is checked"), !Checked(Lens) && !Checked(Wind));
		TestTrue(TEXT("choosing one clears it"), Lens.Execute() && !Panel->GetFilter().IsActive() && Checked(Lens));

		const TWeakPtr<SDreamTuningPanel> Gone = Panel;
		Panel.Reset();
		if (!TestFalse(TEXT("the panel is gone, its menus' entries are not"), Gone.IsValid()))
		{
			return false;
		}
		TestTrue(TEXT("none of them is checked any longer"), !Checked(SkyA) && !Checked(SkyB) && !Checked(Lens) && !Checked(Wind));
		SkyB.Execute();
		Wind.Execute();
		TestTrue(TEXT("and they do nothing"), Model->GetSky() == A && !Checked(SkyB) && !Checked(Wind));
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
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_View"));
		FTestLevel::Use(*Sky, Style);
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		// (The lens' settings: the other cards have words of theirs too.)
		auto CountShown = [&Panel]
		{
			int32 Count = 0;
			for (const FCard& Card : GetCards())
			{
				Count += Card.Category == ECategory::Lens ? Panel->GetShown(Card.Member).Num() : 0;
			}
			return Count;
		};
		auto CountAll = [&Panel]
		{
			int32 Count = 0;
			for (const FCard& Card : GetCards())
			{
				for (int32 Part = 0; Part < Card.Parts.Num(); ++Part)
				{
					Count += Panel->GetShown(Card.Member, Part).Num();
				}
			}
			return Count;
		};

		// The lens page: a card an effect, all of its settings in it and no others, the common ones first.
		TestTrue(TEXT("it opens on the lens"), Panel->GetCategory() == ECategory::Lens && !Panel->GetFilter().IsActive());
		for (const FCard& Card : GetCards())
		{
			if (Card.Category != ECategory::Lens)
			{
				continue;
			}
			const TSharedPtr<IDetailsView> View = Panel->FindView(Card.Member);
			if (!TestTrue(FString::Printf(TEXT("%s has its card"), *Card.Member.ToString()), View.IsValid()))
			{
				continue;
			}
			const TArray<FName>& Common = Card.Parts[0].Common;
			TArray<FName> All = Common;
			All.Append(Card.Parts[0].Advanced);
			TestTrue(FString::Printf(TEXT("%s: the card has all its settings"), *Card.Member.ToString()), Panel->GetShown(Card.Member) == All);
			// (A directed effect's tier is a row of its own, over the card's settings.)
			TArray<FName> Settings = Common;
			Settings.Remove(Card.Directing);
			TArray<FName> Rows = Displayed(*View, Card.Member);
			Rows.SetNum(FMath::Min(Rows.Num(), Settings.Num()));
			TestTrue(FString::Printf(TEXT("%s: its rows begin with the common settings (%s)"), *Card.Member.ToString(), *Join(Displayed(*View, Card.Member))), Rows == Settings);
			const bool bOwn = !View->GetPropertiesInOrderDisplayed().ContainsByPredicate([&Card](const FPropertyPath& Path)
			{
				return Path.IsValid() && Path.GetRootProperty().Property.IsValid() && Path.GetRootProperty().Property->GetFName() != Card.Member;
			});
			TestTrue(FString::Printf(TEXT("%s: no other effect's rows"), *Card.Member.ToString()), bOwn);
			TestTrue(FString::Printf(TEXT("%s: it can be edited"), *Card.Member.ToString()), View->IsPropertyEditingEnabled());
		}

		// The other categories: the connected ones their own cards, the others none (nothing in them that does nothing).
		for (int32 Index = 0; Index < int32(ECategory::Count); ++Index)
		{
			if (ECategory(Index) != ECategory::Lens)
			{
				Panel->ShowCategory(ECategory(Index));
				// (The Directing page has no cards: its view of the tiers. Nor has the Moments page: what the sky does now.)
				const TSharedPtr<IDetailsView> Tiers = Panel->GetDirectingView();
				const bool bShows = CountAll() > 0 || (Tiers && !Tiers->GetSelectedObjects().IsEmpty()) || Panel->IsShowingMoments();
				TestEqual(FString::Printf(TEXT("category %d shows settings while it is connected"), Index), bShows, IsConnected(ECategory(Index)));
				TestFalse(FString::Printf(TEXT("category %d shows no lens card"), Index), Panel->FindView(TEXT("LensFlare")).IsValid());
			}
		}

		// (The common page: no cards of its own yet.)
		Panel->ShowCategory(ECategory::Common);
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
		Search(TEXT("thunder"));
		TestTrue(TEXT("thunder: the sound page's card too"), Panel->GetShown(TEXT("Thunder")).Contains(TEXT("ThunderMaxDistance")));
		Search(TEXT("xylophone"));
		TestEqual(TEXT("a word on no card finds nothing"), CountAll(), 0);
		Search(TEXT("   "));
		TestTrue(TEXT("nothing to search: the category again"), !Panel->GetFilter().IsActive() && CountAll() == 0);

		// A category picked while searching ends the search: it is shown, not more results.
		Search(TEXT("halo"));
		Panel->ShowCategory(ECategory::Common);
		TestTrue(TEXT("searching, then a category that is not connected: it, and no results"), Panel->GetCategory() == ECategory::Common
			&& !Panel->GetFilter().IsActive() && Panel->GetFilter().Search.IsEmpty() && CountAll() == 0);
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
			if (Card.Category != ECategory::Lens)
			{
				continue;
			}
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
			TUniquePtr<FTestLevel> Scene;
			UWorld* World = nullptr;
			ADreamSky* Sky = nullptr;
			UDreamSkyStyle* Style = nullptr;
			TSharedPtr<SDreamTuningPanel> Panel;
			double Started = 0.0;
		};
		const TSharedRef<FState> State = MakeShared<FState>();
		State->Scene = MakeUnique<FTestLevel>(*this);
		if (!State->Scene->HasBegun())
		{
			return false;
		}
		State->World = State->Scene->World.Get();
		State->Sky = State->Scene->AddSky();
		State->Style = State->Scene->AddStyle(TEXT("DS_Play"));
		const FString WhilePlaying = State->Scene->NewName(TEXT("DS_Playing"));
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
		// Its window at one size whatever the editor's settings held, put back once both sessions are over.
		const TSharedRef<DreamQA::FPinnedPlayWindow> PlayWindow = MakeShared<DreamQA::FPinnedPlayWindow>();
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
			Then([this, State, WhilePlaying]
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
				TestTrue(TEXT("playing: no copy"), !WhilePlaying.IsEmpty() && !Model.CopyStyle(Model.GetTarget(), WhilePlaying).bOk && State->Sky->Style == State->Style);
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
		Then([PlayWindow] { PlayWindow->Restore(); });
		Then([this, State]
		{
			TestFalse(TEXT("turned on in one session and off in the other, both kept"), State->Style->LensDirt.bEnabled);
			State->Panel.Reset();
			State->Scene.Reset();
		});
		return true;
	}

	/** Where the English of the settings' names and tooltips is kept for Tools/Localization/build_locres.py. */
	static FString FieldTextsFile()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("DreamDynamicWorld"));
		return Plugin ? FPaths::Combine(Plugin->GetBaseDir(), TEXT("Tools/Localization/settings-en.json")) : FString();
	}

	/** Them as that file has them: {namespace: {key: English}}, sorted, tabs and LF. */
	static FString FieldTextsJson(TConstArrayView<FFieldText> Texts)
	{
		const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		for (const FFieldText& Text : Texts)
		{
			const TSharedPtr<FJsonObject>* Found = nullptr;
			if (!Root->TryGetObjectField(Text.Namespace, Found))
			{
				Root->SetObjectField(Text.Namespace, MakeShared<FJsonObject>());
				Root->TryGetObjectField(Text.Namespace, Found);
			}
			(*Found)->SetStringField(Text.Key, Text.Source);
		}
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Root, Writer);
		return Out.Replace(TEXT("\r\n"), TEXT("\n")) + TEXT("\n");
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningDirectingTest, "DreamWorld.Tuning.Directing", Flags)
	bool FDreamTuningDirectingTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Directing"));
		FTestLevel::Use(*Sky, Style);

		// Every effect the style directs has its tier on one card: the card whose directing, Artistic, is the one the style
		// directs that effect by.
		TArray<const FCard*> Directed;
		for (const FCard& Card : GetCards())
		{
			if (Card.IsDirected())
			{
				Directed.Add(&Card);
			}
		}
		for (int32 Index = 0; Index < int32(EDreamSkyDirected::Num); ++Index)
		{
			const EDreamSkyDirected Effect = EDreamSkyDirected(Index);
			TArray<FName> By;
			for (const FCard* Card : Directed)
			{
				FDreamSkyDirecting* Directing = DirectingOf(*Style, *Card);
				if (!TestNotNull(*FString::Printf(TEXT("%s: its directing"), *Card->Member.ToString()), Directing))
				{
					continue;
				}
				const FDreamSkyDirecting Was = *Directing;
				Directing->Mode = EDreamSkyEffectMode::Art;
				if (Style->Directed(Effect).Mode == EDreamSkyEffectMode::Art)
				{
					By.Add(Card->Member);
				}
				*Directing = Was;
			}
			TestEqual(FString::Printf(TEXT("%s is directed on one card (%s)"), *StaticEnum<EDreamSkyDirected>()->GetNameStringByIndex(Index), *Join(By)), By.Num(), 1);
		}
		TestEqual(TEXT("as many directed cards as directed effects"), Directed.Num(), int32(EDreamSkyDirected::Num));

		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		FRows Handles(Style);
		for (const FCard* Card : Directed)
		{
			const FString What = Card->Member.ToString();
			Panel->ShowCard(Card->Member);
			const TSharedPtr<IDetailsView> View = Panel->FindView(Card->Member);
			FDreamSkyDirecting* Directing = DirectingOf(*Style, *Card);
			const TSharedPtr<IPropertyHandle> Tier = Handles.Find(Card->PathOf(Card->Directing) + TEXT(".Mode"));
			if (!TestTrue(What + TEXT(": its card is shown"), View.IsValid() && Panel->GetCategory() == Card->Category && Panel->IsCardOpen(Card->Member))
				|| !TestTrue(What + TEXT(": its tier's handle"), Tier.IsValid()) || !Directing)
			{
				continue;
			}
			auto Leaf = [](const FPropertyPath& Path) { return Path.IsValid() ? Path.GetLeafMostProperty().Property.Get() : nullptr; };
			auto FieldsOpen = [&View, &Leaf]
			{
				// (A details view opens and folds its rows as it ticks.)
				View->Tick(FGeometry(), 0.0, 0.0f);
				return View->GetPropertyRowNumbers().ContainsByPredicate([&Leaf](const TPair<int32, FPropertyPath>& Row)
				{
					const FProperty* Shown = Leaf(Row.Value);
					return Shown && Shown->GetOwnerStruct() == FDreamSkyDirecting::StaticStruct() && Shown->GetFName() == GET_MEMBER_NAME_CHECKED(FDreamSkyDirecting, Size);
				});
			};
			const TArray<FPropertyPath> Shown = View->GetPropertiesInOrderDisplayed();
			const FProperty* First = Shown.IsEmpty() ? nullptr : Leaf(Shown[0]);
			TestTrue(What + TEXT(": the tier is the card's first row"), First && First->GetOwnerStruct() == FDreamSkyDirecting::StaticStruct() && First->GetFName() == GET_MEMBER_NAME_CHECKED(FDreamSkyDirecting, Mode));
			TestFalse(What + TEXT(": in the Realistic tier its fields are folded"), FieldsOpen());

			// Enhanced: the fields show the tier's values; Custom: they open to be set, and keep what they had.
			Tier->SetValue(uint8(EDreamSkyEffectMode::Enhanced));
			Panel->Refresh();
			TestFalse(What + TEXT(": Enhanced shows its values in the fields"), Directing->IsPhysical());
			TestFalse(What + TEXT(": in Enhanced its fields are folded"), FieldsOpen());
			const FDreamSkyDirecting Enhanced = *Directing;
			Tier->SetValue(uint8(EDreamSkyEffectMode::Custom));
			Panel->Refresh();
			TestTrue(What + TEXT(": in Custom its fields are open"), FieldsOpen());
			TestEqual(What + TEXT(": Custom starts from the values shown"), Directing->Size, Enhanced.Size);
			Tier->SetValue(uint8(EDreamSkyEffectMode::Real));
			Panel->Refresh();
			TestFalse(What + TEXT(": Realistic again: folded"), FieldsOpen());
			TestTrue(What + TEXT(": Realistic again: nothing changed"), Directing->IsPhysical());
		}

		// The Directing page: every directed effect's tier and nothing else, kept where its card keeps it.
		Panel->ShowCategory(ECategory::Directing);
		const TSharedPtr<IDetailsView> Page = Panel->GetDirectingView();
		if (TestTrue(TEXT("the Directing page is shown"), Page.IsValid() && Page->GetSelectedObjects().Num() == 1 && Page->GetSelectedObjects()[0].Get() == Style))
		{
			TArray<FString> Paths;
			for (const FPropertyPath& Path : Page->GetPropertiesInOrderDisplayed())
			{
				Paths.Add(Path.ToString(TEXT(".")));
			}
			TArray<FString> Expected;
			for (const FCard* Card : Directed)
			{
				Expected.Add(Card->PathOf(Card->Directing) + TEXT(".Mode"));
			}
			TestEqual(FString::Printf(TEXT("its rows are the tiers (%s)"), *FString::Join(Paths, TEXT(" "))), Paths, Expected);
			TestTrue(TEXT("they can be set there"), Page->IsPropertyEditingEnabled());

			// A tier set there is the card's.
			const FCard* First = Directed[0];
			const TSharedPtr<IPropertyHandle> Tier = Handles.Find(First->PathOf(First->Directing) + TEXT(".Mode"));
			Tier->SetValue(uint8(EDreamSkyEffectMode::Art));
			TestTrue(TEXT("the page's tier is the card's"), DirectingOf(*Style, *First)->Mode == EDreamSkyEffectMode::Art);
			Tier->SetValue(uint8(EDreamSkyEffectMode::Real));
		}
		Panel->ShowCategory(ECategory::Lens);
		TestTrue(TEXT("away from the page, its view holds nothing"), Page && Page->GetSelectedObjects().IsEmpty());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningLooksTest, "DreamWorld.Tuning.Looks", Flags)
	bool FDreamTuningLooksTest::RunTest(const FString& Parameters)
	{
		// The style's layer looks are found by their struct: a card each, on the Directing page, a row for every layer.
		TArray<const FCard*> LooksCards;
		for (const FCard& Card : GetCards())
		{
			if (!Card.Parts.IsEmpty() && Card.Parts[0].SettingsStruct() == FDreamSkyLayerLooks::StaticStruct())
			{
				LooksCards.Add(&Card);
			}
		}
		TArray<FName> Members;
		for (TFieldIterator<FStructProperty> It(UDreamSkyStyle::StaticClass()); It; ++It)
		{
			if (IsLayerLooks(**It))
			{
				Members.Add(It->GetFName());
			}
		}
		TArray<FName> Layers;
		for (TFieldIterator<FProperty> It(FDreamSkyLayerLooks::StaticStruct()); It; ++It)
		{
			if (IsEditable(**It))
			{
				Layers.Add(It->GetFName());
			}
		}
		TestEqual(TEXT("a card for each of the style's layer looks"), LooksCards.Num(), Members.Num());
		TestTrue(TEXT("the style has its layer looks"), Members.Contains(GET_MEMBER_NAME_CHECKED(UDreamSkyStyle, Looks)));
		TestEqual(TEXT("one row per adjustable layer"), Layers.Num(), int32(EDreamSkyLayer::Num) - 1);
		TestFalse(TEXT("no optics row on the Looks card"), Layers.Contains(GET_MEMBER_NAME_CHECKED(FDreamSkyLayerLooks, Optics)));
		TestTrue(TEXT("no optics choice for new modifiers"), StaticEnum<EDreamSkyLayer>()->HasMetaData(TEXT("Hidden"), int32(EDreamSkyLayer::Optics)));
		for (const FCard* Card : LooksCards)
		{
			const FString What = Card->Member.ToString();
			TestTrue(What + TEXT(": on the Directing page"), Card->Category == ECategory::Directing && Members.Contains(Card->Member));
			TestEqual(What + TEXT(": a row for every adjustable layer, in order"), Card->Parts[0].All(), Layers);
			TestTrue(What + TEXT(": the rows are looks"), Algo::AllOf(Card->Parts[0].All(), [](FName Name)
			{
				const FProperty* Property = FDreamSkyLayerLooks::StaticStruct()->FindPropertyByName(Name);
				return Property && IsLayerLook(*Property);
			}));
		}
		TestTrue(TEXT("the Directing page is connected"), IsConnected(ECategory::Directing));
		if (LooksCards.IsEmpty())
		{
			return false;
		}

		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Looks"));
		FTestLevel::Use(*Sky, Style);
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);

		// On the page: the looks over the tiers, set there into the style.
		const FCard& Card = *LooksCards[0];
		Panel->ShowCategory(ECategory::Directing);
		const TSharedPtr<IDetailsView> View = Panel->FindView(Card.Member);
		const TSharedPtr<IDetailsView> Page = Panel->GetDirectingView();
		if (!TestTrue(TEXT("the card is shown on the page"), View.IsValid() && View->GetSelectedObjects().Num() == 1 && View->GetSelectedObjects()[0].Get() == Style)
			|| !TestTrue(TEXT("and the tiers under it"), Page.IsValid() && Page->GetSelectedObjects().Num() == 1))
		{
			return false;
		}
		TArray<FString> Paths;
		for (const FPropertyPath& Path : View->GetPropertiesInOrderDisplayed())
		{
			Paths.Add(Path.ToString(TEXT(".")));
		}
		TArray<FString> Expected;
		for (const FName& Layer : Layers)
		{
			Expected.Add(Card.PathOf(Layer));
		}
		TestEqual(FString::Printf(TEXT("its rows are the layers (%s)"), *FString::Join(Paths, TEXT(" "))), Paths, Expected);
		TestTrue(TEXT("they can be set there"), View->IsPropertyEditingEnabled());
		FRows Handles(Style);
		const TSharedPtr<IPropertyHandle> Clouds = Handles.Find(Card.PathOf(GET_MEMBER_NAME_CHECKED(FDreamSkyLayerLooks, Clouds)));
		if (TestTrue(TEXT("the clouds' look has a handle"), Clouds.IsValid()))
		{
			Clouds->SetValue(uint8(EDreamSkyLayerLook::Painted));
			TestEqual(TEXT("a look set there is the style's"), Style->Looks.Get(EDreamSkyLayer::Clouds), EDreamSkyLayerLook::Painted);
			TestTrue(TEXT("and shows as changed"), FModel::IsModified(*Style, Card, GET_MEMBER_NAME_CHECKED(FDreamSkyLayerLooks, Clouds)));
			Clouds->SetValue(uint8(EDreamSkyLayerLook::AsStyle));
		}

		// The sky as a whole is the level's sky's Cloud Look.
		const EDreamSkyCloudLook Was = Sky->CloudLook;
		const EDreamSkyCloudLook Other = Was == EDreamSkyCloudLook::Painted ? EDreamSkyCloudLook::Toon : EDreamSkyCloudLook::Painted;
		TestTrue(TEXT("the sky's look can be set"), Model->SetCloudLook(Model->GetTarget(), Other));
		TestEqual(TEXT("it is the level's sky's"), Sky->CloudLook, Other);
		TestTrue(TEXT("and the page shows it"), Model->GetCloudLook() == Other);
		Model->SetCloudLook(Model->GetTarget(), Was);

		// A search finds a layer by its name, the card's rows alone.
		FFilter Filter;
		Filter.Search = TEXT("Clouds");
		Panel->SetFilter(Filter);
		TestTrue(TEXT("a search finds the clouds' look"), Panel->GetShown(Card.Member).Contains(GET_MEMBER_NAME_CHECKED(FDreamSkyLayerLooks, Clouds)));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningTextsTest, "DreamWorld.Tuning.Texts", Flags)
	bool FDreamTuningTextsTest::RunTest(const FString& Parameters)
	{
		// The English the translations are made from is what the engine reads from the code now.
		const TArray<FFieldText> Texts = GatherFieldTexts(GetCards());
		const FString Fresh = FieldTextsJson(Texts);
		FString Kept;
		FFileHelper::LoadFileToString(Kept, *FieldTextsFile());
		if (Kept.Replace(TEXT("\r\n"), TEXT("\n")) != Fresh)
		{
			const FString Written = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DreamWorld/settings-en.json"));
			FFileHelper::SaveStringToFile(Fresh, *Written, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			AddError(FString::Printf(TEXT("%s is not the settings' English as the code has it now: it is written to %s; copy it over, translate what is new or changed in zh-Hans.json and run build_locres.py"),
				*FieldTextsFile(), *Written));
		}
		const int32 Names = Algo::CountIf(Texts, [](const FFieldText& Text) { return Text.Namespace == TEXT("UObjectDisplayNames"); });
		TestTrue(TEXT("names and tooltips of every setting on the cards"), Names > 85 && Texts.Num() - Names > 50);

		bool bLocalizedNames = true;
		GConfig->GetBool(TEXT("Internationalization"), TEXT("ShouldUseLocalizedPropertyNames"), bLocalizedNames, GEditorSettingsIni);
		if (!bLocalizedNames)
		{
			AddWarning(TEXT("this editor shows the properties' names in English (Editor Preferences, Region & Language): their translations are not checked"));
		}

		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		FTestLevel::Use(*Sky, Scene.AddStyle(TEXT("DS_Texts")));
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const FCard& Flare = CardOf(TEXT("LensFlare"));
		const FProperty* Intensity = FDreamSkyLensFlare::StaticStruct()->FindPropertyByName(TEXT("Intensity"));
		auto Finds = [&Model, &Flare](const FString& Search)
		{
			FFilter Filter;
			Filter.Search = Search;
			return Model->GetShown(Flare, Filter).Contains(FName(TEXT("Intensity")));
		};

		const FString Language = FInternationalization::Get().GetCurrentLanguage()->GetName();
		ON_SCOPE_EXIT
		{
			FInternationalization::Get().SetCurrentLanguage(Language);
		};
		FInternationalization::Get().SetCurrentLanguage(TEXT("zh-Hans"));

		// In Chinese every one of them has its translation, as the engine looks it up: the plugin's files are loaded, and
		// their hashes and English are the engine's.
		int32 Untranslated = 0;
		for (const FFieldText& Text : Texts)
		{
			if (Text.Namespace == TEXT("UObjectDisplayNames") && !bLocalizedNames)
			{
				continue;
			}
			FText Found;
			if (!FText::FindTextInLiveTable_Advanced(Text.Namespace, Text.Key, Found, &Text.Source) || Found.ToString() == Text.Source)
			{
				if (++Untranslated <= 5)
				{
					AddError(FString::Printf(TEXT("zh-Hans: %s, %s is not translated"), *Text.Namespace, *Text.Key));
				}
			}
		}
		TestEqual(TEXT("zh-Hans: none left untranslated"), Untranslated, 0);

		// Searching finds a setting by its Chinese name, its English one and its name in the code.
		if (bLocalizedNames)
		{
			const FString Chinese = Intensity->GetDisplayNameText().ToString();
			TestTrue(FString::Printf(TEXT("zh-Hans: the name is Chinese (%s)"), *Chinese), Chinese != TEXT("Intensity") && !Chinese.IsEmpty());
			TestTrue(TEXT("zh-Hans: found by its Chinese name"), Finds(Chinese));
			TestFalse(TEXT("zh-Hans: and not by any word"), Finds(Chinese + TEXT("x")));
		}
		TestTrue(TEXT("zh-Hans: found by its English name"), Finds(TEXT("intensity")));
		TestTrue(TEXT("zh-Hans: found by the card's English name and its own"), Finds(TEXT("lens flare intensity")));

		FInternationalization::Get().SetCurrentLanguage(TEXT("en"));
		TestEqual(TEXT("en: the English name"), Intensity->GetDisplayNameText().ToString(), FString(TEXT("Intensity")));
		TestTrue(TEXT("en: found by it"), Finds(TEXT("intensity")));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningFoldTest, "DreamWorld.Tuning.Fold", Flags)
	bool FDreamTuningFoldTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		FTestLevel::Use(*Sky, Scene.AddStyle(TEXT("DS_Fold")));
		const TArray<FString> UsersFolded = GetDefault<UDreamTuningSettings>()->CollapsedCards;
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);

		// (The cards of the category it shows: the others have nothing shown, and are not open.)
		TestTrue(TEXT("every card of the lens opens open"), Algo::AllOf(GetCards(), [&Panel](const FCard& Card) { return Card.Category != ECategory::Lens || Panel->IsCardOpen(Card.Member); }));
		Panel->SetCardCollapsed(TEXT("LensDirt"), true);
		Panel->SetCardCollapsed(TEXT("ScreenFrost"), true);
		Panel->SetCardCollapsed(TEXT("ScreenFrost"), true);
		TestTrue(TEXT("two folded, the others open"), !Panel->IsCardOpen(TEXT("LensDirt")) && !Panel->IsCardOpen(TEXT("ScreenFrost")) && Panel->IsCardOpen(TEXT("LensFlare")));
		TestEqual(TEXT("kept in the settings, once each"), FString::Join(Scene.Settings->CollapsedCards, TEXT(" ")), FString(TEXT("LensDirt ScreenFrost")));
		TestTrue(TEXT("a folded card keeps its settings"), Panel->GetShown(TEXT("LensDirt")).Num() == CardOf(TEXT("LensDirt")).Parts[0].Common.Num() + CardOf(TEXT("LensDirt")).Parts[0].Advanced.Num());

		// A search shows what it finds, folded or not; folded again after it.
		FFilter Filter;
		Filter.Search = TEXT("scale");
		Panel->SetFilter(Filter);
		TestTrue(TEXT("searching: the folded card's setting is shown"), Panel->IsCardOpen(TEXT("LensDirt")) && Panel->GetShown(TEXT("LensDirt")).Contains(FName(TEXT("Scale"))));
		Panel->SetFilter(FFilter());
		TestFalse(TEXT("the search over: folded again"), Panel->IsCardOpen(TEXT("LensDirt")));

		// The panel opened again folds them as they were.
		const TSharedRef<SDreamTuningPanel> Again = SNew(SDreamTuningPanel).Model(Model);
		TestTrue(TEXT("a new panel: the same two folded"), !Again->IsCardOpen(TEXT("LensDirt")) && !Again->IsCardOpen(TEXT("ScreenFrost")) && Again->IsCardOpen(TEXT("LensGlare")));
		Again->SetCardCollapsed(TEXT("LensDirt"), false);
		TestTrue(TEXT("opened again"), Panel->IsCardOpen(TEXT("LensDirt")) && FString::Join(Scene.Settings->CollapsedCards, TEXT(" ")) == TEXT("ScreenFrost"));
		TestTrue(TEXT("the user's own have not changed"), GetDefault<UDreamTuningSettings>()->CollapsedCards == UsersFolded);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningLayersTest, "DreamWorld.Tuning.Layers", Flags)
	bool FDreamTuningLayersTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		FPlainVariable PlainLook(TEXT("DreamSky.CloudRender.Look"));
		ADreamSky* Sky = Scene.AddSky();
		// (No style of its own: the style is locked, the level's settings are not.)
		FTestLevel::Use(*Sky, nullptr);
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		int32 Saved = 0;
		Model->SaveSettings = [&Saved](UObject&) { ++Saved; };
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);

		const FCard& Clock = CardOf(TEXT("Clock"));
		const FCard& Lights = CardOf(TEXT("AtmosphereLights"));
		const FCard& Clouds = CardOf(TEXT("Clouds"));
		const FCard& Look = CardOf(TEXT("CloudLook"));
		TestTrue(TEXT("the style is locked"), Model->GetLock() == ELock::Defaults && !Model->CanEdit(Clouds.Parts[0]));
		TestTrue(TEXT("the level's part is not"), Clock.Parts[0].Layer == ELayer::Level && Model->CanEdit(Clock.Parts[0]) && Model->GetOwner(Clock.Parts[0]) == Sky);
		TestTrue(TEXT("nor the project's"), Lights.Parts[0].Layer == ELayer::Project && Model->CanEdit(Lights.Parts[0]));
		const UObject* Defaults = Model->GetOwner(Lights.Parts[0]);
		TestTrue(TEXT("the project's part edits its settings' class defaults"), Defaults && Defaults->HasAnyFlags(RF_ClassDefaultObject) && Defaults->GetClass() == Lights.Parts[0].OwnerClass());
		TestEqual(TEXT("nothing is written to the project's config by looking"), Saved, 0);
		TestFalse(TEXT("project settings are never modified here"), Model->IsModified(Lights.Parts[0], TEXT("SunIlluminance")));
		Panel->ShowCategory(ECategory::Time);
		const TSharedPtr<IDetailsView> ClockView = Panel->FindView(TEXT("Clock"));
		const TSharedPtr<IDetailsView> SunView = Panel->FindView(TEXT("Sun"));
		TestTrue(TEXT("the clock's view can be edited"), ClockView.IsValid() && ClockView->IsPropertyEditingEnabled());
		TestTrue(TEXT("the sun's style view cannot"), SunView.IsValid() && !SunView->IsPropertyEditingEnabled());
		TestTrue(TEXT("a level setting is shown"), Panel->GetShown(TEXT("Clock")).Contains(TEXT("TimeOfDay")));
		TestEqual(TEXT("a level setting's favourite key"), Clock.Parts[1].KeyOf(TEXT("DayLengthMinutes")), FString(TEXT("DreamSky:Clock.DayLengthMinutes")));
		TestEqual(TEXT("a project setting's favourite key"), Lights.Parts[0].KeyOf(TEXT("SunIlluminance")), FString(TEXT("DreamAtmosphereSettings:SunIlluminance")));

		// The level's overrides: off the card until it shows them, and counted when they are on.
		const int32 OverridePart = Clouds.Parts.IndexOfByPredicate([](const FPart& Part) { return Part.bOverrides; });
		if (TestTrue(TEXT("the clouds' card has overrides"), OverridePart != INDEX_NONE))
		{
			Model->SetOverridesShown(Clouds, false);
			TestEqual(TEXT("no overrides shown"), Model->GetShown(Clouds, FFilter(), OverridePart).Num(), 0);
			Model->SetOverridesShown(Clouds, true);
			TestTrue(TEXT("overrides shown"), Model->AreOverridesShown(Clouds) && Model->GetShown(Clouds, FFilter(), OverridePart).Contains(TEXT("Coverage")));
			TestEqual(TEXT("none on"), Model->CountOverrides(Clouds), 0);
			Sky->CloudOverrides.bOverride_Coverage = true;
			Sky->CloudOverrides.bOverride_Speed = true;
			TestEqual(TEXT("two on"), Model->CountOverrides(Clouds), 2);
			TestTrue(TEXT("kept in the user's settings"), !Scene.Settings->ShownOverrides.IsEmpty());
			Model->SetOverridesShown(Clouds, false);
		}

		// One Advanced on a card, over every part's advanced settings, folded: the project's fog settings are under it
		// with the style's, not under an Advanced of their own.
		Panel->ShowCategory(ECategory::Fog);
		const TArray<FName> ProjectFog = { TEXT("FogDensityScale"), TEXT("FogForwardScattering") };
		TestTrue(TEXT("the fog card has one Advanced, folded"), Panel->HasAdvanced(TEXT("WeatherFog")) && !Panel->IsAdvancedOpen(TEXT("WeatherFog")));
		TestTrue(TEXT("the project's fog settings are under it"), Panel->GetRows(TEXT("WeatherFog"), 1, true) == ProjectFog && Panel->GetRows(TEXT("WeatherFog"), 1, false).IsEmpty());
		TestTrue(TEXT("with the style's advanced ones"), !Panel->GetRows(TEXT("WeatherFog"), 0, true).IsEmpty() && !Panel->GetRows(TEXT("WeatherFog"), 0, false).IsEmpty());
		const TSharedPtr<IDetailsView> FogMain = Panel->FindView(TEXT("WeatherFog"), 1);
		const TSharedPtr<IDetailsView> FogAdvanced = Panel->FindAdvancedView(TEXT("WeatherFog"), 1);
		TestTrue(TEXT("the project part's own view lays nothing out"), FogMain.IsValid() && FogMain->GetSelectedObjects().IsEmpty());
		TestTrue(TEXT("its advanced view the project's settings"), FogAdvanced.IsValid() && FogAdvanced->GetSelectedObjects().Num() == 1
			&& FogAdvanced->GetSelectedObjects()[0].Get() == Model->GetOwner(CardOf(TEXT("WeatherFog")).Parts[1]));
		Panel->SetAdvancedOpen(TEXT("WeatherFog"), true);
		TestTrue(TEXT("it opens"), Panel->IsAdvancedOpen(TEXT("WeatherFog")));
		FFilter FogFilter;
		FogFilter.Search = TEXT("fog density scale");
		Panel->SetFilter(FogFilter);
		TestTrue(TEXT("a filter shows what it finds with the others, under no Advanced"), Panel->GetRows(TEXT("WeatherFog"), 1, false).Contains(TEXT("FogDensityScale"))
			&& !Panel->HasAdvanced(TEXT("WeatherFog")));
		Panel->SetFilter(FFilter());
		TestEqual(TEXT("nothing is written to the project's config by opening it"), Saved, 0);

		// Another actor of the level's: its settings are there only with one in the level, and are that one's.
		const FCard& LevelWind = CardOf(TEXT("LevelWind"));
		UClass* WindClass = FindObject<UClass>(FTopLevelAssetPath(TEXT("/Script/DreamWind.DreamWindGlobal")));
		TestTrue(TEXT("with no wind actor, its part has nothing to show"), Model->GetOwner(LevelWind.Parts[0]) == nullptr && Model->GetShown(LevelWind, FFilter(), 0).IsEmpty()
			&& !Model->CanEdit(LevelWind.Parts[0]));
		TestTrue(TEXT("but the project's default wind does"), Model->GetShown(CardOf(TEXT("DefaultWind")), FFilter(), 0).Contains(TEXT("Speed")));
		if (TestNotNull(TEXT("the wind actor's class"), WindClass))
		{
			FActorSpawnParameters SpawnParameters;
			SpawnParameters.ObjectFlags |= RF_Transactional;
			AActor* Wind = Sky->GetWorld()->SpawnActor(WindClass, nullptr, nullptr, SpawnParameters);
			TestTrue(TEXT("with one, its part is that one's"), Wind && Model->GetOwner(LevelWind.Parts[0]) == Wind && Model->CanEdit(LevelWind.Parts[0])
				&& Model->GetShown(LevelWind, FFilter(), 0).Contains(TEXT("Speed")) && Model->GetShown(LevelWind, FFilter(), 1).Contains(TEXT("Preset")));
			Panel->ShowCategory(ECategory::Wind);
			TestTrue(TEXT("and on the panel, under its one Advanced"), Panel->GetRows(TEXT("LevelWind"), 0, false).Contains(TEXT("Speed"))
				&& Panel->GetRows(TEXT("LevelWind"), 0, true).Contains(TEXT("GustWavelength")) && Panel->HasAdvanced(TEXT("LevelWind")));
			if (Wind)
			{
				Sky->GetWorld()->EditorDestroyActor(Wind, false);
			}
		}

		// The Cloud Look: the card shows the parts of the sky's look alone, and changes it.
		TestTrue(TEXT("the look card has its menu"), Look.bLookMenu);
		auto CountLookParts = [&]
		{
			int32 Shown = 0;
			for (const FPart& Part : Look.Parts)
			{
				Shown += Model->IsLookShown(Part) ? 1 : 0;
			}
			return Shown;
		};
		TestTrue(TEXT("Set the look to Toon"), Model->SetCloudLook(Model->GetTarget(), EDreamSkyCloudLook::Toon));
		TestTrue(TEXT("Toon shown"), Model->GetShownCloudLook() == EDreamSkyCloudLook::Toon && Model->IsLookShown(Look.Parts[4]) && !Model->IsLookShown(Look.Parts[0]));
		TestEqual(TEXT("Toon's two parts"), CountLookParts(), 2);
		Panel->ShowCategory(ECategory::Clouds);
		TestTrue(TEXT("Toon's settings shown on the panel"), Panel->GetShown(TEXT("CloudLook"), 5).Contains(TEXT("Bands")) && Panel->GetShown(TEXT("CloudLook"), 2).IsEmpty());
		TestTrue(TEXT("Set the look to Painted"), Model->SetCloudLook(Model->GetTarget(), EDreamSkyCloudLook::Painted));
		TestTrue(TEXT("the sky's look changed"), Sky->CloudLook == EDreamSkyCloudLook::Painted && Model->GetCloudLook() == EDreamSkyCloudLook::Painted);
		TestTrue(TEXT("Painted shown"), Model->IsLookShown(Look.Parts[2]) && !Model->IsLookShown(Look.Parts[4]));
		// (Changed elsewhere than its menu: the panel lays the card out again when it looks next.)
		Panel->Refresh();
		TestTrue(TEXT("Painted's settings shown on the panel"), Panel->GetShown(TEXT("CloudLook"), 2).Contains(TEXT("PaintGain")) && Panel->GetShown(TEXT("CloudLook"), 5).IsEmpty());
		PlainLook.Variable->Set(int32(EDreamSkyCloudLook::Realistic), ECVF_SetByConsole);
		TestTrue(TEXT("a session's look is shown over the sky's"), Model->GetShownCloudLook() == EDreamSkyCloudLook::Realistic && Model->GetCloudLook() == EDreamSkyCloudLook::Painted);
		Panel->Refresh();
		TestTrue(TEXT("and its settings on the panel"), Panel->GetShown(TEXT("CloudLook"), 0).Contains(TEXT("Albedo")) && Panel->GetShown(TEXT("CloudLook"), 2).IsEmpty());
		PlainLook.Clear();
		TestTrue(TEXT("no look is changed while it cannot be"), !Model->SetCloudLook(FTarget(), EDreamSkyCloudLook::Toon) && Sky->CloudLook == EDreamSkyCloudLook::Painted);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningWhyTest, "DreamWorld.Tuning.Why", Flags)
	bool FDreamTuningWhyTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Why"));
		FTestLevel::Use(*Sky, Style);
		UWorld* World = Sky->GetWorld();
		UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
		UDreamSkySubsystem* Skies = World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
		if (!TestNotNull(TEXT("the world's clock"), Clock) || !TestNotNull(TEXT("the sky's subsystem"), Skies))
		{
			return false;
		}
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		TSharedPtr<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		// (What the cards say, read in English whatever the editor's language.)
		const FString Language = FInternationalization::Get().GetCurrentLanguage()->GetName();
		ON_SCOPE_EXIT
		{
			FInternationalization::Get().SetCurrentLanguage(Language);
		};
		FInternationalization::Get().SetCurrentLanguage(TEXT("en"));

		// Noon, no weather: the rainbow's centre far under the horizon and no rain; the aurora's sky not dark. The panel
		// says so from the sky's own record of its update, and only so.
		Clock->SetTimeOfDay(12.0f);
		Clock->Tick(0.0f);
		const FDreamSkyWhy& Bow = Skies->GetWhy(EDreamSkyDirected::Rainbow);
		TestTrue(TEXT("the rainbow's record is written"), Bow.bKnown);
		TestTrue(TEXT("noon: no rainbow"), Bow.Shown < 0.02f);
		TestTrue(TEXT("noon: the light too high"), Bow.Get(EDreamSkyWhy::LightHigh) < 0.05f);
		TestTrue(TEXT("noon: no rain"), Bow.Get(EDreamSkyWhy::Rain) < 0.05f);
		TestTrue(TEXT("noon: its switch on"), Bow.Get(EDreamSkyWhy::Switch) == 1.0f);
		const FString BowSays = Panel->DescribeWhy(TEXT("Rainbow")).ToString();
		TestTrue(TEXT("the card names its tier"), BowSays.Contains(UEnum::GetDisplayValueAsText(EDreamSkyEffectMode::Real).ToString()));
		TestTrue(TEXT("the card says it is not showing"), BowSays.Contains(TEXT("Not showing now")));
		TestTrue(TEXT("and why: the light too high"), BowSays.Contains(TEXT("too high")));
		TestTrue(TEXT("and why: no rain"), BowSays.Contains(TEXT("no rain or fog")));
		TestFalse(TEXT("and not what did not hold it back"), BowSays.Contains(TEXT("turned off")));
		const FDreamSkyWhy& Aurora = Skies->GetWhy(EDreamSkyDirected::Aurora);
		TestTrue(TEXT("noon: the aurora's sky not dark"), Aurora.Shown < 0.02f && Aurora.Get(EDreamSkyWhy::Hours) < 0.05f);
		TestTrue(TEXT("the aurora's card says the sky is not dark"), Panel->DescribeWhy(TEXT("Aurora")).ToString().Contains(TEXT("not dark")));
		TestTrue(TEXT("a card that is not directed says nothing"), Panel->DescribeWhy(TEXT("Dome")).IsEmpty());
		// (No weather: no heat, no ice. No eclipse on the day, which no tier makes.)
		const FDreamSkyWhy& Haze = Skies->GetWhy(EDreamSkyDirected::HeatHaze);
		TestTrue(TEXT("noon, no weather: no shimmer, no mirage"), Haze.Shown < 0.02f && Haze.Get(EDreamSkyWhy::AirHeat) < 0.05f && Haze.Get(EDreamSkyWhy::GroundHeat) < 0.05f);
		TestTrue(TEXT("noon: the sun high enough"), Haze.Get(EDreamSkyWhy::SunHigh) == 1.0f);
		TestTrue(TEXT("the heat haze's card says the air is not hot enough"), Panel->DescribeWhy(TEXT("HeatHaze")).ToString().Contains(TEXT("air is not hot enough")));
		const FDreamSkyWhy& Pillars = Skies->GetWhy(EDreamSkyDirected::LightPillars);
		TestTrue(TEXT("noon: no light pillars, the sky not dark and no ice near the ground"),
			Pillars.Shown < 0.02f && Pillars.Get(EDreamSkyWhy::Hours) < 0.05f && Pillars.Get(EDreamSkyWhy::GroundIce) < 0.05f);
		const FString PillarsSay = Panel->DescribeWhy(TEXT("LightPillars")).ToString();
		TestTrue(TEXT("the light pillars' card says the sky is not dark, and there is no ice"), PillarsSay.Contains(TEXT("not dark")) && PillarsSay.Contains(TEXT("no ice near the ground")));
		const FDreamSkyWhy& Eclipse = Skies->GetWhy(EDreamSkyDirected::Eclipse);
		if (Eclipse.Get(EDreamSkyWhy::EclipseNow) <= 0.0f)
		{
			TestTrue(TEXT("no eclipse on the day: the card says none comes now"), Panel->DescribeWhy(TEXT("Eclipse")).ToString().Contains(TEXT("no eclipse now")));
		}
		Style->Eclipse.bFromSunAndMoon = false;
		Clock->Tick(0.0f);
		TestTrue(TEXT("the date's eclipses off: none now, and the card says the date brings none"),
			Eclipse.Get(EDreamSkyWhy::EclipseNow) == 0.0f && Panel->DescribeWhy(TEXT("Eclipse")).ToString().Contains(TEXT("the date brings none")));
		Style->Eclipse.bFromSunAndMoon = true;
		Clock->Tick(0.0f);

		// Every directed effect's record is written by the update, and its card says something of it.
		for (const FCard& Card : GetCards())
		{
			if (Card.IsDirected())
			{
				const EDreamSkyDirected Effect = EffectOf(Card);
				TestTrue(FString::Printf(TEXT("%s: its effect"), *Card.Member.ToString()), Effect != EDreamSkyDirected::Num);
				TestTrue(FString::Printf(TEXT("%s: its record written"), *Card.Member.ToString()), Effect != EDreamSkyDirected::Num && Skies->GetWhy(Effect).bKnown);
				TestFalse(FString::Printf(TEXT("%s: its card's line"), *Card.Member.ToString()), Panel->DescribeWhy(Card.Member).IsEmpty());
			}
		}

		// A preview shows it whatever the conditions, says so, and leaves the style as it was; ended, the conditions hold again.
		const FDreamSkyDirecting Was = Style->Rainbow.Directing;
		const bool bWasDirty = Style->GetPackage()->IsDirty();
		Panel->SetPreview(TEXT("Rainbow"), true);
		Clock->Tick(0.0f);
		TestTrue(TEXT("previewing"), Panel->IsPreviewing(TEXT("Rainbow")) && Bow.bPreview);
		TestTrue(TEXT("previewed: the rainbow shows at noon"), Bow.Shown >= 0.02f);
		TestTrue(TEXT("previewed: the card says so"), Panel->DescribeWhy(TEXT("Rainbow")).ToString().Contains(TEXT("previewing")));
		TestTrue(TEXT("previewed: the style unchanged"), Style->Rainbow.Directing.Mode == Was.Mode && Style->Rainbow.Directing.Waive == Was.Waive
			&& Style->Rainbow.Directing.Frame == Was.Frame && Style->GetPackage()->IsDirty() == bWasDirty);
		Panel->SetPreview(TEXT("Rainbow"), false);
		Clock->Tick(0.0f);
		TestTrue(TEXT("ended: no rainbow at noon again"), !Bow.bPreview && Bow.Shown < 0.02f);
		// (The light pillars previewed at noon: the ice and the dark not asked; still the lights the glare finds.)
		Panel->SetPreview(TEXT("LightPillars"), true);
		Clock->Tick(0.0f);
		TestTrue(TEXT("previewed: the light pillars at noon"), Pillars.Shown >= 0.02f);
		TestTrue(TEXT("previewed: they still need lights in the picture"), Panel->DescribeWhy(TEXT("LightPillars")).ToString().Contains(TEXT("bright lights")));
		Panel->SetPreview(TEXT("LightPillars"), false);
		Clock->Tick(0.0f);
		TestTrue(TEXT("ended: no light pillars at noon again"), Pillars.Shown < 0.02f);

		// Closing the panel ends its previews.
		Panel->SetPreview(TEXT("Aurora"), true);
		TestTrue(TEXT("the aurora previewing"), Skies->IsPreviewing(EDreamSkyDirected::Aurora));
		Panel.Reset();
		TestFalse(TEXT("closed: no preview left"), Skies->IsPreviewing(EDreamSkyDirected::Aurora));
		Clock->Tick(0.0f);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDreamTuningMomentsTest, "DreamWorld.Tuning.Moments.Basics", Flags)
	bool FDreamTuningMomentsTest::RunTest(const FString& Parameters)
	{
		FTestLevel Scene(*this);
		if (!Scene.HasBegun())
		{
			return false;
		}
		ADreamSky* Sky = Scene.AddSky();
		UDreamSkyStyle* Style = Scene.AddStyle(TEXT("DS_Moments"));
		FTestLevel::Use(*Sky, Style);
		UWorld* World = Sky->GetWorld();
		UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
		UDreamSkySubsystem* Skies = World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
		if (!TestNotNull(TEXT("the world's clock"), Clock) || !TestNotNull(TEXT("the sky's subsystem"), Skies))
		{
			return false;
		}
		const TSharedRef<FModel> Model = MakeShared<FModel>(Scene.Settings.Get());
		TSharedPtr<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(Model);
		const FString Language = FInternationalization::Get().GetCurrentLanguage()->GetName();
		ON_SCOPE_EXIT
		{
			FInternationalization::Get().SetCurrentLanguage(Language);
		};
		FInternationalization::Get().SetCurrentLanguage(TEXT("en"));
		Clock->SetTimeOfDay(12.0f);
		Clock->Tick(0.0f);
		TestTrue(TEXT("the rainbow's tier in the style is Realistic"), Style->Rainbow.Directing.Mode == EDreamSkyEffectMode::Real);

		auto Make = [](const TCHAR* Name, int32 Priority, EDreamSkyEffectMode Mode)
		{
			UDreamSkyModifier* Modifier = NewObject<UDreamSkyModifier>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UDreamSkyModifier::StaticClass(), Name));
			Modifier->Priority = Priority;
			Modifier->FadeInSeconds = 0.0f;
			Modifier->FadeOutSeconds = 0.0f;
			FDreamSkyDirectingOverride& Over = Modifier->Settings.Directing.AddDefaulted_GetRef();
			Over.Effect = EDreamSkyDirected::Rainbow;
			Over.Directing.Mode = Mode;
			return Modifier;
		};
		// (Twice: the directing goes on from the last update's alphas.)
		auto Update = [Clock] { Clock->Tick(0.0f); Clock->Tick(0.0f); };

		// No moment: none named.
		const FDreamSkyWhy& Bow = Skies->GetWhy(EDreamSkyDirected::Rainbow);
		TestTrue(TEXT("no moment: none named"), Bow.Moment.IsNone() && !Bow.bModified && !Bow.bMomentShows && !Bow.bMomentTier);
		TestFalse(TEXT("no moment: the card names none"), Panel->DescribeWhy(TEXT("Rainbow")).ToString().Contains(TEXT("moment")));

		// A moment that puts it in the Artistic tier: it names it, the tier, and that it shows whatever the conditions.
		UDreamSkyModifier* Art = Make(TEXT("DM_ArtBow"), 0, EDreamSkyEffectMode::Art);
		Skies->AddModifier(Art, 0.0f);
		Update();
		TestTrue(TEXT("Artistic: the moment named"), Bow.Moment == Art->GetFName() && Bow.MomentAlpha == 1.0f);
		TestTrue(TEXT("Artistic: another tier"), Bow.bMomentTier && Bow.MomentTier == EDreamSkyEffectMode::Art);
		TestTrue(TEXT("Artistic: the conditions waived"), Bow.bMomentShows);
		const FString ArtSays = Panel->DescribeWhy(TEXT("Rainbow")).ToString();
		TestTrue(FString::Printf(TEXT("Artistic: the card says the moment puts it in the tier (%s)"), *ArtSays), ArtSays.Contains(FString::Printf(TEXT("the moment %s puts it in the Artistic tier (100%% in)"), *Art->GetName())));
		TestTrue(FString::Printf(TEXT("Artistic: and that it makes it show (%s)"), *ArtSays), ArtSays.Contains(FString::Printf(TEXT("the moment %s makes it show whatever the world's conditions"), *Art->GetName())));
		TestFalse(TEXT("Artistic: no plain modifier line"), ArtSays.Contains(TEXT("a sky modifier directs it")));

		// One above it in the Realistic tier, as the style: it is on top, and only directs it.
		UDreamSkyModifier* Real = Make(TEXT("DM_RealBow"), 5, EDreamSkyEffectMode::Real);
		Skies->AddModifier(Real, 0.0f);
		Update();
		TestTrue(TEXT("on top: the higher priority named"), Bow.Moment == Real->GetFName());
		TestTrue(TEXT("on top: the style's tier, nothing waived"), !Bow.bMomentTier && !Bow.bMomentShows);
		const FString RealSays = Panel->DescribeWhy(TEXT("Rainbow")).ToString();
		TestTrue(FString::Printf(TEXT("on top: it directs it (%s)"), *RealSays), RealSays.Contains(FString::Printf(TEXT("the moment %s directs it now (100%% in)"), *Real->GetName())));

		// A Custom tier that waives the conditions, half in.
		Skies->RemoveModifier(Real, 0.0f);
		UDreamSkyModifier* Waived = Make(TEXT("DM_WaivedBow"), 9, EDreamSkyEffectMode::Custom);
		Waived->Settings.Directing[0].Directing.Waive = 1.0f;
		Skies->SetModifierAlpha(Waived, 0.5f);
		Update();
		TestTrue(TEXT("half in: named, its share"), Bow.Moment == Waived->GetFName() && FMath::IsNearlyEqual(Bow.MomentAlpha, 0.5f, 0.01f));
		TestTrue(TEXT("half in: Custom is another tier, and waived"), Bow.bMomentTier && Bow.MomentTier == EDreamSkyEffectMode::Custom && Bow.bMomentShows);
		TestTrue(TEXT("half in: the card gives the share"), Panel->DescribeWhy(TEXT("Rainbow")).ToString().Contains(TEXT("(50% in)")));
		Skies->RemoveModifier(Waived, 0.0f);
		Skies->RemoveModifier(Art, 0.0f);
		Update();
		TestTrue(TEXT("all gone: none named"), Bow.Moment.IsNone() && !Bow.bModified);

		// The Moments page: shown in its category, with the sun and the moments in effect.
		Panel->ShowCategory(ECategory::Moments);
		TestTrue(TEXT("the Moments page shown"), Panel->IsShowingMoments());
		TestTrue(TEXT("no moments: says so"), Panel->DescribeMoments().ToString().Contains(TEXT("No moment")));
		TestTrue(TEXT("no pin: the sun where the clock has it"), Panel->DescribeSun().ToString().Contains(TEXT("where the clock has it")));
		UDreamSkyModifier* Held = Make(TEXT("DM_HeldSun"), 1, EDreamSkyEffectMode::Real);
		Held->Settings.Directing.Reset();
		Held->Settings.bOverride_SunPlace = true;
		Held->Settings.SunPlace.Azimuth = 90.0f;
		Held->Settings.SunPlace.Elevation = 10.0f;
		Held->bPauseClock = true;
		Skies->AddModifier(Held, 0.0f);
		Skies->AddModifier(Art, 0.0f);
		Update();
		const FString SunSays = Panel->DescribeSun().ToString();
		TestTrue(FString::Printf(TEXT("held: the sun held, the clock still (%s)"), *SunSays), SunSays.Contains(TEXT("held in place by a moment (90° from north, 10° up)")) && SunSays.Contains(TEXT("stands still")));
		TestTrue(TEXT("two in effect: says how many"), Panel->DescribeMoments().ToString().StartsWith(TEXT("2 in effect")));
		const TArray<FText> Rows = Panel->DescribeStackRows();
		if (TestEqual(TEXT("a row for each entry"), Rows.Num(), 2))
		{
			const FString First = Rows[0].ToString();
			const FString Second = Rows[1].ToString();
			TestTrue(FString::Printf(TEXT("in the order they go on, the lower priority first (%s | %s)"), *First, *Second), First.StartsWith(Art->GetName()) && Second.StartsWith(Held->GetName()));
			TestTrue(FString::Printf(TEXT("the rainbow's row: who holds it, its priority, how far in, its fade, what it changes (%s)"), *First),
				First.Contains(TEXT(" · Script · priority 0 · 100% · holds until removed · Rainbow: Artistic tier")));
			TestTrue(FString::Printf(TEXT("the sun's row: where it holds the sun, and the clock (%s)"), *Second),
				Second.Contains(TEXT("holds the sun 90° from north, 10° up · stops the clock")));
		}
		TestFalse(TEXT("a modifier made while running has no asset to locate"), SDreamTuningPanel::Locate(Held));
		Held->Settings.bOverride_SunIntensity = true;
		Held->Settings.bOverride_FogDensity = true;
		Held->bUsePostProcess = true;
		const FString Changes = SDreamTuningPanel::DescribeChanges(*Held).ToString();
		TestTrue(FString::Printf(TEXT("its values named, and its post process (%s)"), *Changes), Changes.StartsWith(TEXT("Sun Intensity, Fog Density · holds the sun")) && Changes.EndsWith(TEXT("· post process")));
		TestTrue(TEXT("one that changes nothing says so"), SDreamTuningPanel::DescribeChanges(*NewObject<UDreamSkyModifier>()).ToString() == TEXT("changes nothing"));
		Held->bUsePostProcess = false;
		Held->Settings.bOverride_SunIntensity = false;
		Held->Settings.bOverride_FogDensity = false;
		Held->bPauseClock = false;
		Update();
		TestTrue(TEXT("held, the clock running: says so"), Panel->DescribeSun().ToString().Contains(TEXT("the clock runs on")));
		Skies->ClearModifiers(0.0f);
		Update();
		Panel->ShowCategory(ECategory::Directing);
		TestFalse(TEXT("another page: Moments not shown"), Panel->IsShowingMoments());

		// A layer's look a moment sets: the Looks card says which, and from which moment.
		TestTrue(TEXT("no moment: the clouds' look says nothing"), Panel->DescribeLayerLook(EDreamSkyLayer::Clouds).IsEmpty());
		UDreamSkyModifier* Toon = Make(TEXT("DM_ToonClouds"), 2, EDreamSkyEffectMode::Real);
		Toon->Settings.Directing.Reset();
		FDreamSkyLayerLookOverride& LookOver = Toon->Settings.Looks.AddDefaulted_GetRef();
		LookOver.Layer = EDreamSkyLayer::Clouds;
		LookOver.Look = EDreamSkyLayerLook::Painted;
		const FString CloudChanges = SDreamTuningPanel::DescribeChanges(*Toon).ToString();
		FDreamSkyLayerLookOverride& OldOptics = Toon->Settings.Looks.AddDefaulted_GetRef();
		OldOptics.Layer = EDreamSkyLayer::Optics;
		OldOptics.Look = EDreamSkyLayerLook::Toon;
		TestEqual(TEXT("the moment summary omits the obsolete optics override"), SDreamTuningPanel::DescribeChanges(*Toon).ToString(), CloudChanges);
		Skies->AddModifier(Toon, 0.0f);
		Update();
		TestTrue(TEXT("no moment label for optics"), Panel->DescribeLayerLook(EDreamSkyLayer::Optics).IsEmpty());
		const FString LookSays = Panel->DescribeLayerLook(EDreamSkyLayer::Clouds).ToString();
		TestTrue(FString::Printf(TEXT("the clouds' look from the moment (%s)"), *LookSays), LookSays == FString::Printf(TEXT("Now Painted, from the moment %s"), *Toon->GetName()));
		TestTrue(TEXT("another layer says nothing"), Panel->DescribeLayerLook(EDreamSkyLayer::Stars).IsEmpty());
		Skies->RemoveModifier(Toon, 0.0f);
		Update();
		TestTrue(TEXT("removed: the clouds' look says nothing again"), Panel->DescribeLayerLook(EDreamSkyLayer::Clouds).IsEmpty());

		// Every group of what a modifier does has its own name (translated with the panel's texts).
		for (TFieldIterator<FProperty> It(FDreamSkyModifierSettings::StaticStruct()); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->HasMetaData(TEXT("InlineEditConditionToggle")))
			{
				const FString Category = It->GetMetaData(TEXT("Category"));
				TestFalse(FString::Printf(TEXT("%s: its group (%s) has a name"), *It->GetName(), *Category), FDreamSkyModifierDetails::GroupName(FName(*Category)).IsEmpty());
			}
		}

		// A modifier's details: each of its settings in its group, the fades' with the timing, the post process's alone.
		for (TFieldIterator<FProperty> It(UDreamSkyModifier::StaticClass()); It; ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_Edit))
			{
				continue;
			}
			const FString Category = It->GetMetaData(TEXT("Category"));
			const FDreamSkyModifierDetails::EGroup Expected = Category == TEXT("Fade") ? FDreamSkyModifierDetails::EGroup::Timing
				: Category == TEXT("Post Process") ? FDreamSkyModifierDetails::EGroup::PostProcess : FDreamSkyModifierDetails::EGroup::Action;
			TestTrue(FString::Printf(TEXT("%s (%s): in its group"), *It->GetName(), *Category), FDreamSkyModifierDetails::GroupOf(It->GetFName()) == Expected);
		}
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs ViewArgs;
		ViewArgs.bAllowSearch = false;
		ViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		const TSharedRef<IDetailsView> View = PropertyEditor.CreateDetailView(ViewArgs);
		View->SetObject(Art, true);
		const TArray<FPropertyPath> Shown = View->GetPropertiesInOrderDisplayed();
		auto IndexOf = [&Shown](FName Name)
		{
			return Shown.IndexOfByPredicate([Name](const FPropertyPath& Path) { return Path.IsValid() && Path.GetLeafMostProperty().Property.IsValid() && Path.GetLeafMostProperty().Property->GetFName() == Name; });
		};
		const int32 Priority = IndexOf(GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, Priority));
		const int32 FadeIn = IndexOf(GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, FadeInSeconds));
		const int32 Hold = IndexOf(GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, HoldSeconds));
		const int32 FadeOut = IndexOf(GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, FadeOutSeconds));
		const int32 UsePost = IndexOf(GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, bUsePostProcess));
		TestTrue(FString::Printf(TEXT("the details: what it does, then its timing (in, hold, out), then its post process (%d, %d, %d, %d, %d of %d)"), Priority, FadeIn, Hold, FadeOut, UsePost, Shown.Num()),
			Priority >= 0 && FadeIn > Priority && Hold > FadeIn && FadeOut > Hold && UsePost > FadeOut);
		TestTrue(TEXT("the details: the settings' own row not shown"), IndexOf(GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, Settings)) == INDEX_NONE);
		View->SetObject(nullptr);

		// Its preview: played in the level, held for a while, and nothing saved with it.
		TestTrue(TEXT("the preview plays in the level"), FDreamSkyModifierDetails::GetPreviewSky() == Skies);
		const bool bDirty = World->GetOutermost()->IsDirty();
		Art->FadeInSeconds = 1.0f;
		Art->FadeOutSeconds = 1.0f;
		TestTrue(TEXT("preview: played"), FDreamSkyModifierDetails::TogglePreview(Art) && FDreamSkyModifierDetails::IsInEffect(Art));
		Clock->Tick(1.0f);
		Clock->Tick(0.0f);
		TestTrue(TEXT("preview: faded in"), Skies->GetModifierAlpha(Art) == 1.0f);
		Clock->Tick(FDreamSkyModifierDetails::PreviewHoldSeconds - 0.5f);
		TestTrue(TEXT("preview: held a while where it holds until removed"), Skies->GetModifierAlpha(Art) == 1.0f);
		Clock->Tick(1.0f);
		Clock->Tick(1.0f);
		Clock->Tick(0.0f);
		TestFalse(TEXT("preview: faded out by itself"), FDreamSkyModifierDetails::IsInEffect(Art));
		TestTrue(TEXT("preview: played again"), FDreamSkyModifierDetails::TogglePreview(Art) && FDreamSkyModifierDetails::IsInEffect(Art));
		Clock->Tick(1.0f);
		TestTrue(TEXT("preview: in effect, the button fades it out"), FDreamSkyModifierDetails::TogglePreview(Art));
		Clock->Tick(1.0f);
		Clock->Tick(0.0f);
		TestFalse(TEXT("preview: faded out"), FDreamSkyModifierDetails::IsInEffect(Art));
		TestEqual(TEXT("preview: the level not changed"), World->GetOutermost()->IsDirty(), bDirty);
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
