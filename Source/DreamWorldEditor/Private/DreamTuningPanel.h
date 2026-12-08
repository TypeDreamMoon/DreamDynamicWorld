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
class FSpawnTabArgs;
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

	/** The panel: each card is a details view of the sky's source style with that card's settings alone. */
	class SDreamTuningPanel : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDreamTuningPanel) {}
			SLATE_ARGUMENT(TSharedPtr<FModel>, Model)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args);
		virtual ~SDreamTuningPanel() override;

		/** Takes in which sky, style and level it is on now (a few times a second, and after an undo). */
		void Refresh();

		void ChooseSky(ADreamSky* Sky);
		/** Shows a category's cards; what narrowed them down is cleared. */
		void ShowCategory(ECategory InCategory);
		ECategory GetCategory() const { return Category; }
		void SetFilter(const FFilter& InFilter);
		const FFilter& GetFilter() const { return Filter; }

		FModel& GetModel() const { return *Model; }
		const FTarget& GetTarget() const { return Target; }

		/** Whether a setting can be edited right now: the panel shows what it would edit, and that is not locked. */
		bool IsEditingEnabled() const;

		/** What the entries of its menus do. A menu can outlast the panel: they then do nothing, and are not checked. */
		FUIAction MakeCategoryAction(ECategory InCategory);
		FUIAction MakeSkyAction(ADreamSky* Sky);

		/** A card's details view and the settings in it; null and none while it is not shown. */
		TSharedPtr<IDetailsView> FindView(FName Member) const;
		TArray<FName> GetShown(FName Member) const;

		/** Whether a card shows its settings, not folded down to its title; false while it is not shown. */
		bool IsCardOpen(FName Member) const;
		/** Folds a card down to its title or opens it, as its arrow does (kept in the user's settings). */
		void SetCardCollapsed(FName Member, bool bCollapsed);

		/** The narrowest a number's box is drawn: it takes the whole value column, however wide that is. */
		static constexpr float ValueMinWidth = 140.0f;

	private:
		friend class FCardLayout;

		struct FCardView
		{
			const FCard* Card = nullptr;
			TArray<FName> Shown;
			/** Its advanced settings are shown with the others (while a filter is on). */
			bool bFlat = false;
			TSharedPtr<IDetailsView> View;
			TSharedPtr<SWidget> Widget;
		};

		TSharedRef<SWidget> MakeSearchBar();
		TSharedRef<SWidget> MakeFilters();
		TSharedRef<SWidget> MakeWorldBar();
		TSharedRef<SWidget> MakeStyleBar();
		TSharedRef<SWidget> MakeNotices();
		TSharedRef<SWidget> MakeCategories();
		TSharedRef<SWidget> MakeCard(TSharedRef<FCardView> Card);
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
		FFilter Filter;
		ECategory Category = ECategory::Lens;
		TArray<TSharedRef<FCardView>> Cards;
		TArray<TSharedPtr<ECategory>> Categories;
		TSharedPtr<SListView<TSharedPtr<ECategory>>> CategoryList;
		TSharedPtr<SScrollBox> Contents;
		TSharedPtr<SSearchBox> SearchBox;
		FDelegateHandle RowButtonsHandle;
	};
}
