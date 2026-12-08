// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamTuningCatalog.h"
#include "EditorUndoClient.h"
#include "DreamSkyStyle.h"
#include "UObject/GCObject.h"
#include "UObject/WeakObjectPtrTemplates.h"

class ADreamSky;
class UDreamTuningSettings;
class UWorld;
struct FAssetData;

/**
 * What the Dream World Panel works on, without its widgets: which sky of the level being edited, the style that sky takes
 * its look from, whether it may be edited, and the edits that are no property row's.
 *
 * It always works on the source style (ADreamSky::Style, or the class defaults while that is empty), never on
 * ADreamSky::GetEffectiveStyle(): with the level's overrides that is a private copy, rebuilt from the source.
 */
namespace DreamWorld::Tuning
{
	/** Why the style cannot be edited. */
	enum class ELock : uint8
	{
		None,
		/** There is no Dream Sky in the level. */
		NoSky,
		/** The sky has no style of its own: it uses the class defaults, which every such sky shares. */
		Defaults,
		/** The style is one of the plugin's own. */
		Plugin,
		/** The style is no asset: nothing would keep the changes. */
		NotAnAsset,
		/** A play session is running, and editing meanwhile was not allowed. */
		Playing,
	};

	/** What the panel shows and edits at a moment. */
	struct FTarget
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ADreamSky> Sky;
		TWeakObjectPtr<UDreamSkyStyle> Style;
		ELock Lock = ELock::NoSky;

		/** A play session is running, and editing meanwhile was not allowed (the level's and the project's settings too). */
		bool bPlaying = false;

		bool operator==(const FTarget& Other) const
		{
			return World.HasSameIndexAndSerialNumber(Other.World) && Sky.HasSameIndexAndSerialNumber(Other.Sky)
				&& Style.HasSameIndexAndSerialNumber(Other.Style) && Lock == Other.Lock && bPlaying == Other.bPlaying;
		}
	};

	/** What narrows the settings down. */
	struct FFilter
	{
		FString Search;
		bool bFavourites = false;
		bool bModified = false;

		bool IsActive() const { return bFavourites || bModified || !Search.TrimStartAndEnd().IsEmpty(); }
		bool operator==(const FFilter& Other) const
		{
			return Search.Equals(Other.Search) && bFavourites == Other.bFavourites && bModified == Other.bModified;
		}
	};

	/** A console variable as it is now. */
	struct FVariableState
	{
		FString Value;
		/** Where the value comes from (the engine's name for it: Console, Commandline, ConsoleVariablesIni...). */
		FString SetBy;
		bool bOverrides = false;
	};

	struct FOutcome
	{
		bool bOk = false;
		/** What was done, what cannot be undone, or why it did not work. */
		FText Message;
	};

	/** Why the style is locked, to show. */
	FText LockReason(ELock Lock);

	/** The row that turns the lens flare on (it has no bool of its own). */
	FText FlareSwitchName();

	FVariableState ReadVariable(const FVariable& Variable);

	/**
	 * Puts a variable back to its default, at which it leaves the settings alone. What was set from the console is taken
	 * off; when something under that sets it as well, the default is set over it for this session. Says so either way, and
	 * why when it could not be put back.
	 */
	FOutcome RestoreVariable(const FVariable& Variable);

	class FModel : public FEditorUndoClient, public FGCObject
	{
	public:
		/** The world and whether it is being played can be a test's own. */
		explicit FModel(UDreamTuningSettings* InSettings, TFunction<UWorld*()> InWorld = nullptr, TFunction<bool()> InIsPlaying = nullptr);
		virtual ~FModel() override;
		UE_NONCOPYABLE(FModel);

		/** The style a sky takes its look from: its own, or the class defaults. */
		static UDreamSkyStyle* SourceStyle(const ADreamSky* Sky);

		/** Why a style cannot be edited, whatever else is going on. */
		static ELock LockOf(const UDreamSkyStyle* Style);

		/** The level being edited (never a play session's). */
		UWorld* GetWorld() const;
		/** Its skies. */
		TArray<ADreamSky*> GetSkies() const;
		/** The sky whose style the world shows, of several. */
		ADreamSky* GetSkyInCharge() const;

		/** The sky the panel works on: the chosen one while it is in the level, else the one in charge. */
		ADreamSky* GetSky() const;
		void ChooseSky(ADreamSky* Sky);

		UDreamSkyStyle* GetStyle() const { return SourceStyle(GetSky()); }
		ELock GetLock() const;
		/** Whether the style can be edited. */
		bool CanEdit() const { return GetLock() == ELock::None; }
		FTarget GetTarget() const;

		/** What a part edits: the style, the settings' class defaults or the sky; null without a sky (or the settings' module). */
		UObject* GetOwner(const FPart& Part) const;
		/** Whether a part can be edited: the style's as CanEdit, the level's and the project's while there is a sky and
		 *  nothing is being played (unless that was allowed). */
		bool CanEdit(const FPart& Part) const;
		static bool CanEdit(const FTarget& Target, const FPart& Part);

		/** Writes project settings to the project's config (DefaultGame.ini); a test can have them kept in memory. */
		TFunction<void(UObject& Settings)> SaveSettings;

		bool IsPlaying() const;
		/** Lets the style be edited until this play session ends (its changes stay afterwards). */
		void AllowEditingWhilePlaying();

		/** Whether the effect is on in the style; not set without a style. */
		TOptional<bool> IsOn(const FCard& Card) const;

		/**
		 * Turns the effect on or off in the style (undoable). The lens flare goes on with the preset it had last, else the
		 * natural one, and off with None. False when the style cannot be edited, or is not On's.
		 */
		bool SetOn(const FTarget& On, const FCard& Card, bool bOn);

		/** The preset the flare goes on with. */
		EDreamSkyLensFlarePreset GetFlarePresetToTurnOn(const UDreamSkyStyle& Style) const;

		/** Whether a setting of a card's first part differs from its default (what Reset to Default puts it back to). */
		static bool IsModified(const UDreamSkyStyle& Style, const FCard& Card, FName Property);
		/** Whether a setting differs from its default: the archetype's for the style and the sky. Project settings have none
		 *  to tell (their class defaults are the settings), and are never modified here. */
		bool IsModified(const FPart& Part, FName Property) const;

		/** The look the sky draws its clouds with now (a session's look over its own), and the one it is saved with. */
		TOptional<EDreamSkyCloudLook> GetShownCloudLook() const;
		TOptional<EDreamSkyCloudLook> GetCloudLook() const;
		/** Gives the sky another Cloud Look (undoable); false when it cannot be edited. */
		bool SetCloudLook(const FTarget& On, EDreamSkyCloudLook Look);
		/** Whether a part is shown with the sky's look (any part that is for no look is). */
		bool IsLookShown(const FPart& Part) const;

		/** Whether a card shows the level's overrides of its settings (kept in the user's settings). */
		bool AreOverridesShown(const FCard& Card) const;
		void SetOverridesShown(const FCard& Card, bool bShown);
		/** How many of the card's overrides are on in the level (of the look shown). */
		int32 CountOverrides(const FCard& Card) const;

		bool IsFavourite(const FString& Path) const;
		void SetFavourite(const FString& Path, bool bFavourite);

		/** Whether a card is folded down to its title (kept in the user's settings). A filter shows it open all the same. */
		bool IsCollapsed(const FCard& Card) const;
		void SetCollapsed(const FCard& Card, bool bCollapsed);

		/**
		 * The settings of a part of the card the filter leaves, in their order on the card. Its words are looked for in the
		 * names of the settings and the card both as the editor shows them and in English, and in the settings' names in the
		 * code. None of a part for another cloud look, or of the overrides while the card does not show them.
		 */
		TArray<FName> GetShown(const FCard& Card, const FFilter& Filter, int32 Part = 0) const;

		/** A name for a copy of the style in /Game that nothing is called yet. */
		FString SuggestCopyName() const;

		/** Why a package name cannot be a new copy's (invalid, outside /Game, taken on disk, in memory or in the asset
		 *  registry); empty when it can. */
		static FText CheckCopyName(const FString& PackageName);

		/**
		 * Copies the style to a new asset and gives it to the sky. Nothing is ever overwritten and nothing is saved. Giving
		 * it to the sky can be undone; the new asset stays, as one duplicated in the Content Browser does.
		 */
		FOutcome CopyStyle(const FTarget& Of, const FString& PackageName);

		/** Whether the style, and the sky, have changes that are not saved. */
		bool IsStyleUnsaved() const;
		bool IsSkyUnsaved() const;

		/** After an undo or a redo of something to do with a sky or a style. */
		FSimpleMulticastDelegate OnUndone;

		//~ FEditorUndoClient
		virtual bool MatchesContext(const FTransactionContext& InContext, const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const override;
		virtual void PostUndo(bool bSuccess) override { OnUndone.Broadcast(); }
		virtual void PostRedo(bool bSuccess) override { PostUndo(bSuccess); }
		//~ FGCObject
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		virtual FString GetReferencerName() const override { return TEXT("DreamWorld::Tuning::FModel"); }

	private:
		/** Remembers the preset the panel's style has, unless it is None. */
		void NoteFlarePreset();
		void HandleAssetRenamed(const FAssetData& Asset, const FString& OldPath);
		void HandleAssetRemoved(const FAssetData& Asset);
		void HandlePreChange(UObject* Object, const class FEditPropertyChain& Chain);
		void HandlePlay(bool bSimulating) { bEditWhilePlaying = false; }

		TObjectPtr<UDreamTuningSettings> Settings;
		TFunction<UWorld*()> World;
		TFunction<bool()> Playing;
		TWeakObjectPtr<ADreamSky> Chosen;
		bool bEditWhilePlaying = false;
		FDelegateHandle PreChangeHandle;
		FDelegateHandle RenamedHandle;
		FDelegateHandle RemovedHandle;
		FDelegateHandle PlayBeginHandle;
		FDelegateHandle PlayEndHandle;
	};
}
