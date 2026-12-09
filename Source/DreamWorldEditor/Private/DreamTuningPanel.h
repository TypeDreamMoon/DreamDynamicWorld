// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DreamTuningModel.h"
#include "Framework/Commands/UIAction.h"
#include "Widgets/SCompoundWidget.h"

class IDetailsView;
class ITableRow;
class SDockTab;
class SScrollBox;
class SSearchBox;
class STableViewBase;
class SVerticalBox;
class UDreamSkyModifier;
class UDreamSkySubsystem;
class FSpawnTabArgs;
struct FDreamSkyWhy;
struct FOnGenerateGlobalRowExtensionArgs;
struct FPropertyRowExtensionButton;
template <typename ItemType> class SListView;

namespace DreamWorld::Tuning
{
	/** The Dream World Panel's tab. */
	extern const FName PanelTabName;
	TSharedRef<SDockTab> SpawnPanelTab(const FSpawnTabArgs& Args);
	FText PanelTitle();
	/** Opens it, or brings it to the front, and has it work on a sky when one is given. */
	void OpenPanel(ADreamSky* Sky = nullptr);

	/** The panel: each card is a details view for each place its settings are kept, with that card's settings alone. */
	class SDreamTuningPanel : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDreamTuningPanel) {}
			SLATE_ARGUMENT(TSharedPtr<FModel>, Model)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args);
		virtual ~SDreamTuningPanel() override;

		/** Takes in which sky, style and level it is on now, and the look its clouds are drawn with (a few times a second, and
		 *  after an undo). */
		void Refresh();

		void ChooseSky(ADreamSky* Sky);
		/** Shows a category's cards; what narrowed them down is cleared. */
		void ShowCategory(ECategory InCategory);
		ECategory GetCategory() const { return Category; }
		void SetFilter(const FFilter& InFilter);
		const FFilter& GetFilter() const { return Filter; }

		FModel& GetModel() const { return *Model; }
		const FTarget& GetTarget() const { return Target; }

		/** Whether a setting of the style can be edited right now: the panel shows what it would edit, and that is not locked. */
		bool IsEditingEnabled() const;
		/** Whether a setting of a part can be edited right now. */
		bool IsEditingEnabled(const FPart& Part) const;

		/** What the entries of its menus do. A menu can outlast the panel: they then do nothing, and are not checked. */
		FUIAction MakeCategoryAction(ECategory InCategory);
		FUIAction MakeSkyAction(ADreamSky* Sky);

		/** The details view of a part of a card and the settings in it; null and none while it is not shown. */
		TSharedPtr<IDetailsView> FindView(FName Member, int32 Part = 0) const;
		/** The view of a part's advanced settings, under the card's Advanced; null while it is not shown. */
		TSharedPtr<IDetailsView> FindAdvancedView(FName Member, int32 Part = 0) const;
		TArray<FName> GetShown(FName Member, int32 Part = 0) const;
		/** The settings of a part in its view, or in its advanced view. */
		TArray<FName> GetRows(FName Member, int32 Part, bool bAdvanced) const;

		/** Whether a card has an Advanced for its parts' advanced settings, and whether it is open (it opens folded). */
		bool HasAdvanced(FName Member) const;
		bool IsAdvancedOpen(FName Member) const;
		void SetAdvancedOpen(FName Member, bool bOpen);

		/** Shows a card, open, in its category. */
		void ShowCard(FName Member);

		/** The Directing page's view of the tiers; null and empty while the page is not shown. */
		TSharedPtr<IDetailsView> GetDirectingView() const { return DirectingView; }

		/**
		 * What a directed card says of its effect over its settings: its tier, and whether it shows now -- if not, why,
		 * as the sky's last update reckoned it (UDreamSkySubsystem::GetWhy); with no reason where none held it back
		 * alone. Empty for a card that is not directed.
		 */
		FText DescribeWhy(FName Member) const;
		/** What a moment (a sky modifier) does to a directed effect now, as its record says: puts it in another tier, makes
		 *  it show whatever the conditions, or else directs it. */
		static TArray<FText> DescribeMoment(const FDreamSkyWhy& Record);

		/** Whether the Moments page is shown. */
		bool IsShowingMoments() const { return bMomentsShown; }
		/** What the Moments page says of the sun: held by a moment (and the clock stopped for it), or where the clock has it. */
		FText DescribeSun() const;
		/** What it says of the sun's three ways (SunWays::Describe). */
		FText DescribeSunWays() const;
		/** What it says over the moments in effect now: how many; or that there are none. */
		FText DescribeMoments() const;
		/** Its list: a line for each entry of the sky's modifier stack, in the order they go on -- its name, who holds it,
		 *  its priority, how far in it is, where it is in its fade (and how long it still holds), and what it changes. */
		TArray<FText> DescribeStackRows() const;
		/** What a sky modifier changes: its values, the tiers and looks it sets, where it holds the sun, its post process. */
		static FText DescribeChanges(const UDreamSkyModifier& Modifier);
		/** Shows an entry's modifier in the content browser; false where it is not an asset (one made while the game runs). */
		static bool Locate(const UDreamSkyModifier* Modifier);
		/** What a moment makes of a layer's look now, over the style's: the look and the moment; empty while none does. */
		FText DescribeLayerLook(EDreamSkyLayer Layer) const;

		/** Shows a directed card's effect for a preview (UDreamSkySubsystem::SetPreview), or ends it; nothing is saved. */
		void SetPreview(FName Member, bool bOn);
		bool IsPreviewing(FName Member) const;

		/** Whether a card shows its settings, not folded down to its title; false while it is not shown. */
		bool IsCardOpen(FName Member) const;
		/** Folds a card down to its title or opens it, as its arrow does (kept in the user's settings). */
		void SetCardCollapsed(FName Member, bool bCollapsed);

		/** The narrowest a number's box is drawn: it takes the whole value column, however wide that is. */
		static constexpr float ValueMinWidth = 140.0f;

	private:
		friend class FCardLayout;

		struct FPartView
		{
			TArray<FName> Shown;
			/** Its common settings (all of them while a filter is on, and the level's overrides with their own Advanced). */
			TSharedPtr<IDetailsView> View;
			/** Its advanced settings, under the card's one Advanced with every other part's. */
			TSharedPtr<IDetailsView> AdvancedView;
		};

		struct FCardView
		{
			const FCard* Card = nullptr;
			/** A view for each of the card's parts. */
			TArray<FPartView> Parts;
			/** Its advanced settings are shown with the others (while a filter is on). */
			bool bFlat = false;
			/** The card's Advanced is open (it opens folded). */
			bool bAdvancedOpen = false;
			TSharedPtr<SWidget> Widget;

			bool IsShown() const { return Parts.ContainsByPredicate([](const FPartView& Part) { return !Part.Shown.IsEmpty(); }); }
			/** Whether a setting of a part goes under the card's Advanced. */
			bool IsAdvanced(int32 Part, FName Name) const;
			/** The settings of a part shown in its view, or in its advanced view. */
			TArray<FName> RowsOf(int32 Part, bool bAdvanced) const;
			bool HasAdvanced() const;
		};

		TSharedRef<SWidget> MakeSearchBar();
		TSharedRef<SWidget> MakeFilters();
		TSharedRef<SWidget> MakeWorldBar();
		TSharedRef<SWidget> MakeStyleBar();
		TSharedRef<SWidget> MakeNotices();
		TSharedRef<SWidget> MakeCategories();
		TSharedRef<SWidget> MakeCard(TSharedRef<FCardView> Card);
		TSharedRef<SWidget> MakeDirectingPage();
		/** The Moments page: where the sun is held and which moments are in effect, as the sky's last update has them. */
		TSharedRef<SWidget> MakeMomentsPage();
		/** A directed card's line of what its effect does now (DescribeWhy), and its preview button. */
		TSharedRef<SWidget> MakeWhy(FName Member);
		/** The sky's subsystem whose update shows what the panel edits: none while another sky is in charge. */
		UDreamSkySubsystem* GetSkySubsystem() const;
		TSharedPtr<IDetailsView> MakePartView(TSharedRef<FCardView> Card, int32 Part, bool bAdvanced);
		TSharedRef<SWidget> MakeCardTitle(TSharedRef<FCardView> Card);
		TSharedRef<SWidget> MakeLookMenu();
		TSharedRef<SWidget> MakeVariableNotice(const FVariable& Variable);
		TSharedRef<SWidget> MakeSkyMenu();
		TSharedRef<SWidget> MakeCategoryMenu();
		TSharedRef<ITableRow> MakeCategoryRow(TSharedPtr<ECategory> Item, const TSharedRef<STableViewBase>& Table);

		/** Shows the cards of the category, or all the filter leaves something of. */
		void ShowCards(bool bNewTarget);
		void AddRowButtons(const FOnGenerateGlobalRowExtensionArgs& Args, TArray<FPropertyRowExtensionButton>& OutButtons);
		void HandleUndone();
		void HandleChanged(UObject* Object, struct FPropertyChangedEvent& Event);
		void CopyStyle();
		bool IsNarrow() const;

		TSharedPtr<FModel> Model;
		FTarget Target;
		/** The cloud look the cards were laid out for. */
		TOptional<EDreamSkyCloudLook> ShownLook;
		FFilter Filter;
		ECategory Category = ECategory::Lens;
		TArray<TSharedRef<FCardView>> Cards;
		/** The Directing page, once it has been shown, and its view. */
		TSharedPtr<SWidget> DirectingPage;
		TSharedPtr<IDetailsView> DirectingView;
		/** The Moments page, once it has been shown, and whether it is now. */
		TSharedPtr<SWidget> MomentsPage;
		bool bMomentsShown = false;
		/** The Moments page's list, and the entries it was laid out for (rows are laid out again when they change). */
		TSharedPtr<SVerticalBox> MomentRows;
		TArray<TPair<TWeakObjectPtr<UDreamSkyModifier>, uint8>> ShownStack;
		void RefreshMomentRows();
		TSharedRef<SWidget> MakeMomentRow(TWeakObjectPtr<UDreamSkyModifier> Modifier, uint8 Source);
		/** An effect's tier has changed: its card's rows are laid out again (on the next refresh, not in the change). */
		bool bTierChanged = false;
		TArray<TSharedPtr<ECategory>> Categories;
		TSharedPtr<SListView<TSharedPtr<ECategory>>> CategoryList;
		TSharedPtr<SScrollBox> Contents;
		TSharedPtr<SSearchBox> SearchBox;
		FDelegateHandle RowButtonsHandle;
	};
}
