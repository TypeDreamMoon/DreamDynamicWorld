// Copyright DreamMoon. All Rights Reserved.
//
// The Dream World Panel: one place for the plugin's settings, by category, an effect a card. A setting stays saved where
// it was (each card says where: the sky style, the project settings or the level's Dream Sky).

#include "DreamTuningPanel.h"
#include "DreamTuningMoments.h"
#include "DreamTuningSettings.h"
#include "DreamTuningSunWays.h"
#include "DreamWorldEditorUI.h"
#include "DreamSky.h"
#include "DreamSkyDirecting.h"
#include "DreamSkyModifier.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyWhy.h"
#include "DreamWorldSubsystem.h"
#include "DreamWeatherPreset.h"
#include "DreamWeatherSubsystem.h"

#include "ContentBrowserModule.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IContentBrowserSingleton.h"
#include "IDetailCustomization.h"
#include "IDetailGroup.h"
#include "IDetailPropertyRow.h"
#include "IDetailTreeNode.h"
#include "IDetailsView.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "SCurveEditor.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

const FName DreamWorld::Tuning::PanelTabName(TEXT("DreamWorldPanel"));

namespace DreamWorld::Tuning::PanelImpl
{
	/** Narrower than this (Slate units), the categories are a menu over the cards instead of a list beside them. */
	constexpr float NarrowWidth = 600.0f;

	/** The panel in the tab, while it is open. */
	static TWeakPtr<SDreamTuningPanel> Opened;

	static TSharedRef<STextBlock> MakeQuietText(const TAttribute<FText>& Text)
	{
		return SNew(STextBlock).Text(Text).ColorAndOpacity(FSlateColor::UseSubduedForeground());
	}

	static TSharedRef<SWidget> MakeLabelled(const FText& Label, TSharedRef<SWidget> Widget)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				MakeQuietText(Label)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Widget
			];
	}

	static TSharedRef<SWidget> MakeComboButton(const TAttribute<FText>& Text, const FText& ToolTip, FOnGetContent OnGetMenu)
	{
		return SNew(SComboButton)
			.ToolTipText(ToolTip)
			.OnGetMenuContent(OnGetMenu)
			.ButtonContent()
			[
				SNew(STextBlock).Text(Text)
			];
	}

	/** One of the toolbar's Dream World menus, as a menu of its own. */
	static TSharedRef<SWidget> MakeToolbarMenu(FName Name, void (*Fill)(UToolMenu*))
	{
		UToolMenus* Menus = UToolMenus::Get();
		if (!Menus->IsMenuRegistered(Name))
		{
			Menus->RegisterMenu(Name)->AddDynamicSection("DreamWorld", FNewToolMenuDelegate::CreateStatic(Fill));
		}
		return Menus->GenerateWidget(Name, FToolMenuContext());
	}

	static void FillPanelConfigs(UToolMenu* Menu)
	{
		FToolMenuSection& Section = Menu->AddSection("Note", LOCTEXT("ConfigsHold", "What a config holds"));
		Section.AddEntry(FToolMenuEntry::InitWidget("NoteText",
			SNew(SBox).WidthOverride(320.0f).Padding(FMargin(12.0f, 4.0f))
			[
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text(LOCTEXT("ConfigsNote", "Project settings, console variables, the time and the weather. Not what is saved in a style: the style asset holds that itself."))
			],
			FText::GetEmpty(), true));
		DreamWorld::EditorUI::FillConfigsMenu(Menu);
	}

	static FText LevelName(const UWorld* World)
	{
		return World ? FText::FromString(FPackageName::GetShortName(World->GetPackage())) : FText::GetEmpty();
	}

	static TSharedRef<SWidget> MakeNotice(const FSlateBrush* Icon, const TAttribute<FText>& Text, const TAttribute<EVisibility>& Visibility,
		TSharedRef<SWidget> Button = SNullWidget::NullWidget)
	{
		return SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("RoundedWarning"))
			.Padding(FMargin(8.0f, 5.0f))
			.Visibility(Visibility)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(SImage).Image(Icon)
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(Text).AutoWrapText(true)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					Button
				]
			];
	}
}

namespace DreamWorld::Tuning
{
	/** Lays a part of a card's details view out: its settings in the cards' order, the advanced ones under Advanced. */
	class FCardLayout : public IDetailCustomization
	{
	public:
		FCardLayout(TWeakPtr<SDreamTuningPanel> InPanel, TWeakPtr<SDreamTuningPanel::FCardView> InView, int32 InPart, bool bInAdvanced)
			: Panel(InPanel)
			, View(InView)
			, PartIndex(InPart)
			, bAdvancedHalf(bInAdvanced)
		{
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{
			TArray<FName> Names;
			Builder.GetCategoryNames(Names);
			for (const FName& Name : Names)
			{
				Builder.HideCategory(Name);
			}
			// (An actor's transform is laid out by the actors' own customization, after this one has seen the categories.)
			Builder.HideCategory(TEXT("TransformCommon"));
			Builder.HideCategory(TEXT("Transform"));
			const TSharedPtr<SDreamTuningPanel::FCardView> Shown = View.Pin();
			if (!Shown || !Shown->Parts.IsValidIndex(PartIndex))
			{
				return;
			}
			const FCard& Card = *Shown->Card;
			const FPart& Part = Card.Parts[PartIndex];
			const TArray<FName> Settings = Shown->RowsOf(PartIndex, bAdvancedHalf);
			IDetailCategoryBuilder& Rows = Builder.EditCategory(*FString::Printf(TEXT("DreamTuning%s%d%s"), *Card.Member.ToString(), PartIndex, bAdvancedHalf ? TEXT("Advanced") : TEXT("")), Card.Title);
			Rows.RestoreExpansionState(false);
			Rows.InitiallyCollapsed(false);
			if (!bAdvancedHalf && Card.Member == FName(TEXT("LensFlare")) && Settings.Contains(FName(TEXT("Preset"))))
			{
				AddFlareSwitch(Rows, Card);
			}
			if (!bAdvancedHalf && !Shown->bFlat && Part.SettingsStruct() == FDreamSkyLayerLooks::StaticStruct())
			{
				AddSkyLook(Rows);
			}
			for (const FName& Name : Settings)
			{
				const TSharedRef<IPropertyHandle> Handle = Builder.GetProperty(FName(*Part.PathOf(Name)), const_cast<UClass*>(Part.OwnerClass()));
				if (!Handle->IsValidHandle())
				{
					continue;
				}
				if (IsDirecting(*Handle->GetProperty()))
				{
					AddDirecting(Rows, Handle);
					continue;
				}
				if (IsLayerLook(*Handle->GetProperty()))
				{
					AddLayerLook(Rows, Handle);
					continue;
				}
				// (The level's overrides keep an Advanced of their own: the card's is over the style's, above them.)
				const bool bOwnAdvanced = Part.bOverrides && !Shown->bFlat && !Part.Common.Contains(Name);
				IDetailPropertyRow& Row = Rows.AddProperty(Handle, bOwnAdvanced ? EPropertyLocation::Advanced : EPropertyLocation::Default);
				if (!Part.bRestAdvanced && !Part.Common.Contains(Name) && !Part.Advanced.Contains(Name))
				{
					Row.DisplayName(FText::Format(LOCTEXT("UnsortedName", "{0} (not sorted)"), Handle->GetPropertyDisplayName()));
				}
				else if (IsNumber(*Handle))
				{
					Widen(Row, Handle);
				}
				else if (IsCurve(*Handle))
				{
					Frame(Row, Handle);
				}
			}
		}

	private:
		static bool IsCurve(const IPropertyHandle& Handle)
		{
			const FStructProperty* Struct = CastField<FStructProperty>(Handle.GetProperty());
			return Struct && (Struct->Struct == FRuntimeFloatCurve::StaticStruct() || Struct->Struct == FRuntimeCurveLinearColor::StaticStruct());
		}

		static SCurveEditor* FindCurveEditor(SWidget& Widget, int32 Depth = 0)
		{
			static const FName CurveEditorType(TEXT("SCurveEditor"));
			if (Widget.GetType() == CurveEditorType)
			{
				return static_cast<SCurveEditor*>(&Widget);
			}
			FChildren* Children = Depth < 12 ? Widget.GetChildren() : nullptr;
			for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
			{
				if (SCurveEditor* Found = FindCurveEditor(*Children->GetChildAt(Index), Depth + 1))
				{
					return Found;
				}
			}
			return nullptr;
		}

		/** Sets a curve preview's time range (the editor keeps its own setter to itself; naming it through a class of its own is allowed). */
		struct FCurveEditorAccess : SCurveEditor
		{
			static void SetInputRange(SCurveEditor& Editor, float Min, float Max)
			{
				void (SCurveEditor::*Set)(float, float) = &FCurveEditorAccess::SetInputMinMax;
				(Editor.*Set)(Min, Max);
			}
		};

		/**
		 * A curve of a single key (or none, or all at one time) previews with its time range fitted to that one time:
		 * labels of -0.00 and 0.00, and a gradient one white block. Such a curve is shown over the range the other curves of
		 * its axis have: -12° to 48° for an elevation, 24 around its key for anything else.
		 */
		static void Frame(IDetailPropertyRow& Row, const TSharedRef<IPropertyHandle>& Handle)
		{
			TSharedPtr<SWidget> NameWidget;
			TSharedPtr<SWidget> ValueWidget;
			Row.GetDefaultWidgets(NameWidget, ValueWidget);
			SCurveEditor* Editor = ValueWidget ? FindCurveEditor(*ValueWidget) : nullptr;
			if (!Editor)
			{
				return;
			}
			float Min = TNumericLimits<float>::Max();
			float Max = TNumericLimits<float>::Lowest();
			for (const FRealCurve* Curve : Editor->GetCurvesToFit())
			{
				if (Curve && Curve->GetNumKeys() > 0)
				{
					float CurveMin = 0.0f;
					float CurveMax = 0.0f;
					Curve->GetTimeRange(CurveMin, CurveMax);
					Min = FMath::Min(Min, CurveMin);
					Max = FMath::Max(Max, CurveMax);
				}
			}
			if (Min <= Max && Max - Min >= 1.0f)
			{
				return;
			}
			const float Key = Min <= Max ? Min : 0.0f;
			const bool bElevation = Handle->GetMetaData(TEXT("XAxisName")).Contains(TEXT("elevation"));
			Editor->SetZoomToFit(true, false);
			FCurveEditorAccess::SetInputRange(*Editor, bElevation ? -12.0f : Key - 12.0f, bElevation ? 48.0f : Key + 12.0f);
			Row.CustomWidget(true)
				.NameContent()
				[
					NameWidget.ToSharedRef()
				]
				.ValueContent()
				.HAlign(HAlign_Fill)
				.MinDesiredWidth(200.0f)
				[
					ValueWidget.ToSharedRef()
				];
		}

		static bool IsNumber(const IPropertyHandle& Handle)
		{
			const FNumericProperty* Number = CastField<FNumericProperty>(Handle.GetProperty());
			return Number && !Number->IsEnum();
		}

		/**
		 * Gives a number's box more room than a details view's own, which never draws it wider than 125: the whole value
		 * column, never narrower than ValueMinWidth. The row stays the property's, with its reset, copy and paste.
		 */
		static void Widen(IDetailPropertyRow& Row, const TSharedRef<IPropertyHandle>& Handle)
		{
			TSharedPtr<SWidget> NameWidget;
			TSharedPtr<SWidget> ValueWidget;
			Row.GetDefaultWidgets(NameWidget, ValueWidget);
			Row.CustomWidget()
				.PropertyHandleList({ Handle })
				.NameContent()
				[
					NameWidget.ToSharedRef()
				]
				.ValueContent()
				.HAlign(HAlign_Fill)
				.MinDesiredWidth(SDreamTuningPanel::ValueMinWidth)
				[
					ValueWidget.ToSharedRef()
				];
		}

		/** The name of a group of a directing's fields, by the last of its category ("Directing|Gate"). */
		static FText DirectingGroupName(const FString& Group)
		{
			if (Group == TEXT("Gate"))
			{
				return LOCTEXT("DirectingGate", "When It Shows");
			}
			if (Group == TEXT("Place"))
			{
				return LOCTEXT("DirectingPlace", "Where It Stands");
			}
			if (Group == TEXT("Scale"))
			{
				return LOCTEXT("DirectingScale", "Size and Brightness");
			}
			return FText::FromString(Group);
		}

		/**
		 * An effect's directing: its tier, named and explained as the effect's directing is, then its fields, open in the
		 * Custom tier to be set; in the others they show the tier's values (FDreamSkyDirecting::ShowPreset), folded and
		 * locked by their own edit condition. Another tier lays the card out again (SDreamTuningPanel::HandleChanged).
		 */
		static void AddDirecting(IDetailCategoryBuilder& Rows, const TSharedRef<IPropertyHandle>& Directing)
		{
			const TSharedPtr<IPropertyHandle> Mode = Directing->GetChildHandle(GET_MEMBER_NAME_CHECKED(FDreamSkyDirecting, Mode), false);
			if (!Mode || !Mode->IsValidHandle())
			{
				Rows.AddProperty(Directing);
				return;
			}
			Rows.AddProperty(Mode.ToSharedRef())
				.DisplayName(Directing->GetPropertyDisplayName())
				.ToolTip(Directing->GetToolTipText());

			uint8 Tier = 0;
			const bool bCustom = Mode->GetValue(Tier) == FPropertyAccess::Success && EDreamSkyEffectMode(Tier) == EDreamSkyEffectMode::Custom;
			// (A group of its own name in each: a view keeps a group open or folded as it was, by its name.)
			IDetailGroup& Fields = Rows.AddGroup(FName(*(Directing->GetProperty()->GetName() + (bCustom ? TEXT("Fields") : TEXT("TierValues")))),
				bCustom ? LOCTEXT("DirectingFields", "Its Fields") : LOCTEXT("DirectingPresetFields", "The Tier's Values (read only)"), false, bCustom);
			TMap<FString, IDetailGroup*> Groups;
			uint32 Count = 0;
			Directing->GetNumChildren(Count);
			for (uint32 Index = 0; Index < Count; ++Index)
			{
				const TSharedPtr<IPropertyHandle> Field = Directing->GetChildHandle(Index);
				if (!Field || !Field->IsValidHandle() || Field->GetProperty() == Mode->GetProperty())
				{
					continue;
				}
				FString Group;
				Field->GetMetaData(TEXT("Category")).Split(TEXT("|"), nullptr, &Group, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
				IDetailGroup* Under = &Fields;
				if (!Group.IsEmpty())
				{
					IDetailGroup*& Found = Groups.FindOrAdd(Group);
					if (!Found)
					{
						Found = &Fields.AddGroup(FName(*Group), DirectingGroupName(Group), true);
					}
					Under = Found;
				}
				IDetailPropertyRow& Row = Under->AddPropertyRow(Field.ToSharedRef());
				if (IsNumber(*Field))
				{
					Widen(Row, Field.ToSharedRef());
				}
			}
		}

		/** The choices of an enum as a row of buttons, one pressed: its entries but the hidden ones, named and explained as
		 *  the enum has them, or named by Name (and then not explained). */
		static TSharedRef<SSegmentedControl<int32>> MakeChoices(const UEnum& Enum, TAttribute<int32> Value, SSegmentedControl<int32>::FOnValueChanged OnChanged,
			TFunction<FText(int64)> Name = nullptr)
		{
			const TSharedRef<SSegmentedControl<int32>> Choices = SNew(SSegmentedControl<int32>).Value(MoveTemp(Value)).OnValueChanged(MoveTemp(OnChanged));
			for (int32 Index = 0; Index < Enum.NumEnums() - 1; ++Index)
			{
				if (!Enum.HasMetaData(TEXT("Hidden"), Index))
				{
					const int64 Entry = Enum.GetValueByIndex(Index);
					Choices->AddSlot(int32(Entry), false)
						.Text(Name ? Name(Entry) : Enum.GetDisplayNameTextByIndex(Index))
						.ToolTip(Name ? FText::GetEmpty() : Enum.GetToolTipTextByIndex(Index));
				}
			}
			Choices->RebuildChildren();
			return Choices;
		}

		/** A look of the sky as the panel names it (the toolbar's and the cards' menus). */
		static FText CloudLookName(int64 Look)
		{
			switch (EDreamSkyCloudLook(Look))
			{
			case EDreamSkyCloudLook::Realistic: return LOCTEXT("LookRealistic", "Realistic");
			case EDreamSkyCloudLook::Painted: return LOCTEXT("LookPainted", "Painted");
			default: return LOCTEXT("LookToon", "Toon");
			}
		}

		/** A layer's look: its choices in a row, the row still the setting's (its reset, copy and paste). */
		void AddLayerLook(IDetailCategoryBuilder& Rows, const TSharedRef<IPropertyHandle>& Handle) const
		{
			const TWeakPtr<SDreamTuningPanel> Weak = Panel;
			const int64 LayerValue = StaticEnum<EDreamSkyLayer>()->GetValueByName(Handle->GetProperty()->GetFName());
			const EDreamSkyLayer Layer = LayerValue == INDEX_NONE ? EDreamSkyLayer::Num : EDreamSkyLayer(LayerValue);
			IDetailPropertyRow& Row = Rows.AddProperty(Handle);
			TSharedPtr<SWidget> NameWidget;
			TSharedPtr<SWidget> ValueWidget;
			Row.GetDefaultWidgets(NameWidget, ValueWidget);
			Row.CustomWidget()
				.PropertyHandleList({ Handle })
				.NameContent()
				[
					NameWidget.ToSharedRef()
				]
				.ValueContent()
				.MinDesiredWidth(SDreamTuningPanel::ValueMinWidth)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						MakeChoices(*StaticEnum<EDreamSkyLayerLook>(),
							TAttribute<int32>::CreateLambda([Handle]
							{
								uint8 Look = 0;
								return Handle->IsValidHandle() && Handle->GetValue(Look) == FPropertyAccess::Success ? int32(Look) : INDEX_NONE;
							}),
							SSegmentedControl<int32>::FOnValueChanged::CreateLambda([Handle](int32 Look)
							{
								if (Handle->IsValidHandle())
								{
									Handle->SetValue(uint8(Look));
								}
							}))
					]
					// (What a moment makes of it now, over the style's.)
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Font(IDetailLayoutBuilder::GetDetailFont())
						.ColorAndOpacity(FStyleColors::AccentYellow)
						.AutoWrapText(true)
						.Visibility_Lambda([Weak, Layer]
						{
							const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
							return Pinned && !Pinned->DescribeLayerLook(Layer).IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
						})
						.Text_Lambda([Weak, Layer]
						{
							const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
							return Pinned ? Pinned->DescribeLayerLook(Layer) : FText::GetEmpty();
						})
					]
				];
		}

		/** The sky's look as a whole, which the layers set to follow the sky take: the level's Dream Sky's Cloud Look. */
		void AddSkyLook(IDetailCategoryBuilder& Rows) const
		{
			const TWeakPtr<SDreamTuningPanel> Weak = Panel;
			const FText Name = LOCTEXT("SkyLook", "The Sky as a Whole");
			const FText ToolTip = LOCTEXT("SkyLookTip", "How the sky is drawn as a whole: the layers set to Follow the Sky take it. It is the Cloud Look of the level's Dream Sky, saved with the level, not in the style; the toolbar's Cloud Look stands in for it this session.");
			FPart Level;
			Level.Layer = ELayer::Level;
			Rows.AddCustomRow(Name)
				.NameContent()
				[
					SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFontBold()).Text(Name).ToolTipText(ToolTip)
				]
				.ValueContent()
				.MinDesiredWidth(SDreamTuningPanel::ValueMinWidth)
				[
					SNew(SBox)
					.ToolTipText(ToolTip)
					.IsEnabled_Lambda([Weak, Level]
					{
						const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
						return Pinned && Pinned->IsEditingEnabled(Level);
					})
					[
						MakeChoices(*StaticEnum<EDreamSkyCloudLook>(),
							TAttribute<int32>::CreateLambda([Weak]
							{
								const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
								const TOptional<EDreamSkyCloudLook> Look = Pinned ? Pinned->GetModel().GetCloudLook() : TOptional<EDreamSkyCloudLook>();
								return Look ? int32(*Look) : INDEX_NONE;
							}),
							SSegmentedControl<int32>::FOnValueChanged::CreateLambda([Weak, Level](int32 Look)
							{
								const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
								if (Pinned && Pinned->IsEditingEnabled(Level) && Pinned->GetModel().SetCloudLook(Pinned->GetTarget(), EDreamSkyCloudLook(Look)))
								{
									GEditor->RedrawLevelEditingViewports();
								}
							}),
							&CloudLookName)
					]
				];
		}

		void AddFlareSwitch(IDetailCategoryBuilder& Rows, const FCard& Card) const
		{
			const FCard* Flare = &Card;
			const TWeakPtr<SDreamTuningPanel> Weak = Panel;
			const FText ToolTip = LOCTEXT("FlareSwitchTip", "Turns the flare on with the preset it had last (Natural if it had none), or off with the preset None.");
			Rows.AddCustomRow(FlareSwitchName())
				.NameContent()
				[
					SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(FlareSwitchName()).ToolTipText(ToolTip)
				]
				.ValueContent()
				[
					SNew(SCheckBox)
					.ToolTipText(ToolTip)
					.IsChecked_Lambda([Weak, Flare]
					{
						const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
						return Pinned && Pinned->GetModel().IsOn(*Flare).Get(false) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
					})
					.OnCheckStateChanged_Lambda([Weak, Flare](ECheckBoxState State)
					{
						if (const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin(); Pinned && Pinned->IsEditingEnabled())
						{
							Pinned->GetModel().SetOn(Pinned->GetTarget(), *Flare, State == ECheckBoxState::Checked);
							GEditor->RedrawLevelEditingViewports();
						}
					})
				];
		}

		TWeakPtr<SDreamTuningPanel> Panel;
		TWeakPtr<SDreamTuningPanel::FCardView> View;
		int32 PartIndex = 0;
		/** It lays out the part's advanced settings, not its common ones. */
		bool bAdvancedHalf = false;
	};

	/** The Directing page: the tier of every directed effect, named by its card, with the way to that card. */
	class FDirectingLayout : public IDetailCustomization
	{
	public:
		explicit FDirectingLayout(TWeakPtr<SDreamTuningPanel> InPanel)
			: Panel(InPanel)
		{
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{
			TArray<FName> Names;
			Builder.GetCategoryNames(Names);
			for (const FName& Name : Names)
			{
				Builder.HideCategory(Name);
			}
			IDetailCategoryBuilder& Rows = Builder.EditCategory(TEXT("DreamTuningDirecting"), CategoryName(ECategory::Directing));
			Rows.RestoreExpansionState(false);
			Rows.InitiallyCollapsed(false);
			for (const FCard& Card : GetCards())
			{
				if (!Card.IsDirected())
				{
					continue;
				}
				const FPart& Part = Card.Parts[0];
				const TSharedRef<IPropertyHandle> Directing = Builder.GetProperty(FName(*Part.PathOf(Card.Directing)), const_cast<UClass*>(Part.OwnerClass()));
				const TSharedPtr<IPropertyHandle> Mode = Directing->IsValidHandle() ? Directing->GetChildHandle(GET_MEMBER_NAME_CHECKED(FDreamSkyDirecting, Mode), false) : nullptr;
				if (!Mode || !Mode->IsValidHandle())
				{
					continue;
				}
				IDetailPropertyRow& Row = Rows.AddProperty(Mode.ToSharedRef());
				TSharedPtr<SWidget> NameWidget;
				TSharedPtr<SWidget> ValueWidget;
				Row.GetDefaultWidgets(NameWidget, ValueWidget);
				const FName Member = Card.Member;
				const TWeakPtr<SDreamTuningPanel> Weak = Panel;
				Row.CustomWidget()
					.PropertyHandleList({ Mode })
					.NameContent()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[
							SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(Card.Title).ToolTipText(Directing->GetToolTipText())
						]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
						[
							SNew(SHyperlink)
							.Text(LOCTEXT("ToCard", "Card"))
							.ToolTipText(FText::Format(LOCTEXT("ToCardTip", "Opens the effect's card ({0}), with the fields of its tier."), CategoryName(Card.Category)))
							.OnNavigate_Lambda([Weak, Member]
							{
								if (const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin())
								{
									Pinned->ShowCard(Member);
								}
							})
						]
					]
					.ValueContent()
					.MinDesiredWidth(SDreamTuningPanel::ValueMinWidth)
					[
						ValueWidget.ToSharedRef()
					];
			}
		}

	private:
		TWeakPtr<SDreamTuningPanel> Panel;
	};

	void SDreamTuningPanel::Construct(const FArguments& Args)
	{
		using namespace PanelImpl;
		Model = Args._Model;
		check(Model);
		for (const FCard& Card : GetCards())
		{
			TSharedRef<FCardView> View = MakeShared<FCardView>();
			View->Card = &Card;
			View->Parts.SetNum(Card.Parts.Num());
			Cards.Add(View);
		}
		for (int32 Index = 0; Index < int32(ECategory::Count); ++Index)
		{
			Categories.Add(MakeShared<ECategory>(ECategory(Index)));
		}

		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		RowButtonsHandle = PropertyEditor.GetGlobalRowExtensionDelegate().AddSP(this, &SDreamTuningPanel::AddRowButtons);
		Model->OnUndone.AddSP(this, &SDreamTuningPanel::HandleUndone);
		FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &SDreamTuningPanel::HandleChanged);

		ChildSlot
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("Brushes.Panel"))
			.Padding(8.0f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					MakeSearchBar()
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
				[
					MakeWorldBar()
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
				[
					MakeStyleBar()
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeNotices()
				]
				+ SVerticalBox::Slot().FillHeight(1.0f).Padding(0.0f, 6.0f, 0.0f, 0.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 8.0f, 0.0f)
					[
						SNew(SBox)
						.WidthOverride(184.0f)
						.Visibility_Lambda([this] { return IsNarrow() ? EVisibility::Collapsed : EVisibility::Visible; })
						[
							MakeCategories()
						]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0f, 0.0f, 0.0f, 6.0f)
						[
							SNew(SBox)
							.Visibility_Lambda([this] { return IsNarrow() ? EVisibility::Visible : EVisibility::Collapsed; })
							[
								MakeComboButton(TAttribute<FText>::CreateLambda([this] { return Filter.IsActive() ? LOCTEXT("AllCategories", "All Categories") : CategoryName(Category); }), LOCTEXT("CategoryTip", "The category shown."),
									FOnGetContent::CreateSP(this, &SDreamTuningPanel::MakeCategoryMenu))
							]
						]
						+ SVerticalBox::Slot().FillHeight(1.0f)
						[
							SAssignNew(Contents, SScrollBox)
						]
					]
				]
			]
		];

		Target = Model->GetTarget();
		ShowCards(true);
		RegisterActiveTimer(0.1f, FWidgetActiveTimerDelegate::CreateLambda([this](double, float)
		{
			Refresh();
			return EActiveTimerReturnType::Continue;
		}));
	}

	SDreamTuningPanel::~SDreamTuningPanel()
	{
		// (Its previews end with it: nothing of them was saved.)
		if (Model)
		{
			if (UWorld* World = Model->GetWorld())
			{
				if (UDreamSkySubsystem* Sky = World->GetSubsystem<UDreamSkySubsystem>())
				{
					Sky->ClearPreviews();
				}
			}
		}
		if (FPropertyEditorModule* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
		{
			PropertyEditor->GetGlobalRowExtensionDelegate().Remove(RowButtonsHandle);
		}
	}

	bool SDreamTuningPanel::IsNarrow() const
	{
		// (No size yet: not drawn yet.)
		const double Width = GetTickSpaceGeometry().GetLocalSize().X;
		return Width > 0.0 && Width < PanelImpl::NarrowWidth;
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeFilters()
	{
		using namespace PanelImpl;
		auto MakeToggle = [this](const FText& Label, const FText& ToolTip, bool FFilter::* Flag)
		{
			return SNew(SCheckBox)
				.Style(FAppStyle::Get(), "DetailsView.SectionButton")
				.ToolTipText(ToolTip)
				.IsChecked_Lambda([this, Flag] { return Filter.*Flag ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this, Flag](ECheckBoxState State)
				{
					// (What has been typed counts at once: the search box tells of it a moment later.)
					FFilter New = Filter;
					New.Search = SearchBox->GetText().ToString();
					New.*Flag = State == ECheckBoxState::Checked;
					SetFilter(New);
				})
				[
					SNew(STextBlock).Text(Label)
				];
		};
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				MakeToggle(LOCTEXT("Favourites", "Favourites"), LOCTEXT("FavouritesTip", "Shows only the settings with a star. The star is at the end of each row, and the stars are kept in your own editor settings."), &FFilter::bFavourites)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
			[
				MakeToggle(LOCTEXT("ModifiedOnly", "Modified Only"), LOCTEXT("ModifiedOnlyTip", "Shows only the settings that differ from their defaults."), &FFilter::bModified)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
			[
				MakeComboButton(LOCTEXT("Configs", "Configs"), LOCTEXT("ConfigsTip", "Save and switch Dream World Configs. They do not hold what is saved in a style."),
					FOnGetContent::CreateStatic(&MakeToolbarMenu, FName("DreamWorldPanel.Configs"), &FillPanelConfigs))
			];
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeSearchBar()
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
				[
					SNew(STextBlock).Font(FAppStyle::Get().GetFontStyle("HeadingExtraSmall")).Text(PanelTitle())
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SAssignNew(SearchBox, SSearchBox)
					.HintText(LOCTEXT("SearchHint", "Search connected settings"))
					.ToolTipText(LOCTEXT("SearchTip", "Searches the names of the connected settings and of their cards, in every category. Every word has to be found."))
					.DelayChangeNotificationsWhileTyping(true)
					.OnTextChanged_Lambda([this](const FText& Text)
					{
						FFilter New = Filter;
						New.Search = Text.ToString();
						if (!(New == Filter))
						{
							SetFilter(New);
						}
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SBox)
					.Visibility_Lambda([this] { return IsNarrow() ? EVisibility::Collapsed : EVisibility::Visible; })
					[
						MakeFilters()
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left)
			[
				SNew(SBox)
				.Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
				.Visibility_Lambda([this] { return IsNarrow() ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					MakeFilters()
				]
			];
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeWorldBar()
	{
		using namespace PanelImpl;
		return SNew(SWrapBox)
			.UseAllottedSize(true)
			.InnerSlotPadding(FVector2D(12.0, 4.0))
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				MakeLabelled(LOCTEXT("Time", "Time"), EditorUI::MakeTimeWidget())
			]
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				MakeLabelled(LOCTEXT("Weather", "Weather"), MakeComboButton(
					TAttribute<FText>::CreateLambda([]
					{
						const UDreamWeatherSubsystem* Weather = UDreamWeatherSubsystem::Get(EditorUI::PreviewWorld());
						const UDreamWeatherPreset* Preset = Weather ? Weather->GetWeatherShown() : nullptr;
						return Preset ? FText::FromString(Preset->GetName()) : LOCTEXT("NoWeather", "None");
					}),
					LOCTEXT("WeatherTip", "Forces a weather until it is handed back to its schedule. It is not saved."),
					FOnGetContent::CreateStatic(&MakeToolbarMenu, FName("DreamWorldPanel.Weather"), &EditorUI::FillWeatherMenu)))
			]
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				MakeLabelled(LOCTEXT("Look", "Cloud Look"), MakeComboButton(
					TAttribute<FText>::CreateLambda([this]
					{
						const ADreamSky* Sky = Model->GetSky();
						if (!Sky)
						{
							return LOCTEXT("NoLook", "None");
						}
						switch (Sky->GetEffectiveCloudLook())
						{
						case EDreamSkyCloudLook::Toon: return LOCTEXT("LookToon", "Toon");
						case EDreamSkyCloudLook::Realistic: return LOCTEXT("LookRealistic", "Realistic");
						case EDreamSkyCloudLook::Painted: return LOCTEXT("LookPainted", "Painted");
						default: return FText::GetEmpty();
						}
					}),
					LOCTEXT("LookTip", "How the clouds are drawn this session, for every sky. It is not saved: each sky keeps its own Cloud Look."),
					FOnGetContent::CreateStatic(&MakeToolbarMenu, FName("DreamWorldPanel.Look"), &EditorUI::FillLookMenu)))
			]
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				SNew(SBox)
				.Visibility_Lambda([this] { return Model->GetSkies().Num() > 1 ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					MakeLabelled(LOCTEXT("Sky", "Sky"), MakeComboButton(
						TAttribute<FText>::CreateLambda([this]
						{
							const ADreamSky* Sky = Model->GetSky();
							return Sky ? FText::FromString(Sky->GetActorLabel()) : FText::GetEmpty();
						}),
						LOCTEXT("SkyTip", "Which of the level's Dream Skies to edit."), FOnGetContent::CreateSP(this, &SDreamTuningPanel::MakeSkyMenu)))
				]
			];
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeStyleBar()
	{
		using namespace PanelImpl;
		return SNew(SWrapBox)
			.UseAllottedSize(true)
			.InnerSlotPadding(FVector2D(8.0, 4.0))
			.Visibility_Lambda([this] { return Model->GetSky() ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				MakeLabelled(LOCTEXT("Style", "Style"),
					SNew(STextBlock)
					.Text_Lambda([this]
					{
						const UDreamSkyStyle* Style = Model->GetStyle();
						return !Style || Style->IsTemplate() ? LOCTEXT("DefaultStyle", "None (plugin default)") : FText::FromString(Style->GetName());
					})
					.ToolTipText_Lambda([this]
					{
						const UDreamSkyStyle* Style = Model->GetStyle();
						return Style ? FText::FromString(Style->GetPathName()) : FText::GetEmpty();
					}))
			]
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(0.0f)
				.ToolTipText(LOCTEXT("BrowseTip", "Find the style in the Content Browser."))
				.Visibility_Lambda([this]
				{
					const UDreamSkyStyle* Style = Model->GetStyle();
					return Style && Style->IsAsset() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.OnClicked_Lambda([this]
				{
					GEditor->SyncBrowserToObject(Model->GetStyle());
					return FReply::Handled();
				})
				[
					SNew(SImage).Image(FAppStyle::Get().GetBrush("Icons.BrowseContent")).ColorAndOpacity(FSlateColor::UseForeground())
				]
			]
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				.Visibility_Lambda([this] { return Model->GetLock() == ELock::None ? EVisibility::Collapsed : EVisibility::Visible; })
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SImage).Image(FAppStyle::Get().GetBrush("Icons.Lock")).ColorAndOpacity(FStyleColors::Warning)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.ColorAndOpacity(FStyleColors::Warning)
					.Text_Lambda([this] { return Model->GetLock() == ELock::Playing ? LOCTEXT("Locked", "Locked") : LOCTEXT("ReadOnly", "Read-only"); })
				]
			]
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.ColorAndOpacity(FStyleColors::Warning)
				.ToolTipText(LOCTEXT("UnsavedTip", "The panel never saves anything. Save as usual (File > Save All)."))
				.Visibility_Lambda([this] { return Model->IsStyleUnsaved() || Model->IsSkyUnsaved() ? EVisibility::Visible : EVisibility::Collapsed; })
				.Text_Lambda([this]
				{
					if (Model->IsStyleUnsaved())
					{
						return Model->IsSkyUnsaved() ? LOCTEXT("BothUnsaved", "Style and level not saved") : LOCTEXT("StyleUnsaved", "Style not saved");
					}
					return LOCTEXT("LevelUnsaved", "Level not saved");
				})
			]
			+ SWrapBox::Slot().VAlign(VAlign_Center)
			[
				SNew(SButton)
				.Text(LOCTEXT("Copy", "Make a Copy for This Level..."))
				.ToolTipText(LOCTEXT("CopyTip", "Copies the style to the project's content and gives the copy to this sky. Existing assets are never overwritten, and nothing is saved. Undo gives the sky its old style back, but the new asset stays."))
				.IsEnabled_Lambda([this] { return !Model->IsPlaying(); })
				.OnClicked_Lambda([this]
				{
					CopyStyle();
					return FReply::Handled();
				})
			];
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeNotices()
	{
		using namespace PanelImpl;
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
			[
				MakeNotice(FAppStyle::Get().GetBrush("Icons.WarningWithColor"),
					TAttribute<FText>::CreateLambda([this]
					{
						const FText Level = LevelName(Model->GetWorld());
						return Model->CanEdit()
							? FText::Format(LOCTEXT("PlayingUnlocked", "Playing. Settings here are for the level being edited, {0}, and style changes stay after playing stops. Time, weather and cloud look change the world being played and are not saved."), Level)
							: FText::Format(LOCTEXT("PlayingLocked", "Playing. The panel stays on the level being edited, {0}, and its settings are locked. Time, weather and cloud look change the world being played and are not saved."), Level);
					}),
					TAttribute<EVisibility>::CreateLambda([this] { return Model->IsPlaying() ? EVisibility::Visible : EVisibility::Collapsed; }),
					SNew(SButton)
					.Text(LOCTEXT("EditPlaying", "Edit While Playing"))
					.ToolTipText(LOCTEXT("EditPlayingTip", "Unlocks the settings until playing stops. Changes to the style stay afterwards."))
					.Visibility_Lambda([this] { return Model->GetLock() == ELock::Playing ? EVisibility::Visible : EVisibility::Collapsed; })
					.OnClicked_Lambda([this]
					{
						Model->AllowEditingWhilePlaying();
						Refresh();
						return FReply::Handled();
					}))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
			[
				MakeNotice(FAppStyle::Get().GetBrush("Icons.Lock"),
					TAttribute<FText>::CreateLambda([this] { return LockReason(Model->GetLock()); }),
					TAttribute<EVisibility>::CreateLambda([this]
					{
						const ELock Lock = Model->GetLock();
						// (The notice over it says so while playing.)
						return Lock == ELock::None || Lock == ELock::NoSky || Lock == ELock::Playing ? EVisibility::Collapsed : EVisibility::Visible;
					}))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f)
			[
				MakeNotice(FAppStyle::Get().GetBrush("Icons.WarningWithColor"),
					TAttribute<FText>::CreateLambda([this]
					{
						const ADreamSky* Sky = Model->GetSky();
						const ADreamSky* InCharge = Model->GetSkyInCharge();
						return FText::Format(LOCTEXT("NotInCharge", "The level has {0} Dream Skies, and {1} is the one in use. Changes to {2} show only if both use the same style."),
							FText::AsNumber(Model->GetSkies().Num()), InCharge ? FText::FromString(InCharge->GetActorLabel()) : FText::GetEmpty(),
							Sky ? FText::FromString(Sky->GetActorLabel()) : FText::GetEmpty());
					}),
					TAttribute<EVisibility>::CreateLambda([this]
					{
						const ADreamSky* InCharge = Model->GetSkyInCharge();
						return InCharge && Model->GetSky() != InCharge ? EVisibility::Visible : EVisibility::Collapsed;
					}))
			];
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeCategories()
	{
		return SAssignNew(CategoryList, SListView<TSharedPtr<ECategory>>)
			.ListItemsSource(&Categories)
			.SelectionMode(ESelectionMode::Single)
			.OnGenerateRow(this, &SDreamTuningPanel::MakeCategoryRow)
			.OnSelectionChanged_Lambda([this](TSharedPtr<ECategory> Item, ESelectInfo::Type Info)
			{
				if (Item && Info != ESelectInfo::Direct)
				{
					ShowCategory(*Item);
				}
			});
	}

	TSharedRef<ITableRow> SDreamTuningPanel::MakeCategoryRow(TSharedPtr<ECategory> Item, const TSharedRef<STableViewBase>& Table)
	{
		const bool bConnected = IsConnected(*Item);
		return SNew(STableRow<TSharedPtr<ECategory>>, Table)
			.Padding(FMargin(6.0f, 5.0f))
			.ToolTipText(bConnected ? FText::GetEmpty() : LOCTEXT("NotConnectedTip", "Not connected yet"))
			[
				SNew(STextBlock)
				.Text(CategoryName(*Item))
				.ColorAndOpacity(bConnected ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground())
			];
	}

	FUIAction SDreamTuningPanel::MakeCategoryAction(ECategory InCategory)
	{
		const TWeakPtr<SDreamTuningPanel> WeakPanel = SharedThis(this);
		return FUIAction(
			FExecuteAction::CreateLambda([WeakPanel, InCategory]
			{
				if (const TSharedPtr<SDreamTuningPanel> Panel = WeakPanel.Pin())
				{
					Panel->ShowCategory(InCategory);
				}
			}),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([WeakPanel, InCategory]
			{
				const TSharedPtr<SDreamTuningPanel> Panel = WeakPanel.Pin();
				return Panel && !Panel->Filter.IsActive() && Panel->Category == InCategory;
			}));
	}

	FUIAction SDreamTuningPanel::MakeSkyAction(ADreamSky* Sky)
	{
		const TWeakPtr<SDreamTuningPanel> WeakPanel = SharedThis(this);
		const TWeakObjectPtr<ADreamSky> Weak(Sky);
		return FUIAction(
			FExecuteAction::CreateLambda([WeakPanel, Weak]
			{
				if (const TSharedPtr<SDreamTuningPanel> Panel = WeakPanel.Pin())
				{
					Panel->ChooseSky(Weak.Get());
				}
			}),
			FCanExecuteAction(),
			FIsActionChecked::CreateLambda([WeakPanel, Weak]
			{
				const TSharedPtr<SDreamTuningPanel> Panel = WeakPanel.Pin();
				return Panel && Weak.IsValid() && Panel->Model->GetSky() == Weak.Get();
			}));
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeCategoryMenu()
	{
		FMenuBuilder Menu(true, nullptr);
		for (const TSharedPtr<ECategory>& Item : Categories)
		{
			const ECategory Shown = *Item;
			Menu.AddMenuEntry(CategoryName(Shown), IsConnected(Shown) ? FText::GetEmpty() : LOCTEXT("NotConnectedTip", "Not connected yet"), FSlateIcon(),
				MakeCategoryAction(Shown), NAME_None, EUserInterfaceActionType::RadioButton);
		}
		return Menu.MakeWidget();
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeSkyMenu()
	{
		FMenuBuilder Menu(true, nullptr);
		for (ADreamSky* Sky : Model->GetSkies())
		{
			const FText Label = FText::FromString(Sky->GetActorLabel());
			Menu.AddMenuEntry(Sky == Model->GetSkyInCharge() ? FText::Format(LOCTEXT("InCharge", "{0} (in use)"), Label) : Label, FText::FromString(Sky->GetPathName()), FSlateIcon(),
				MakeSkyAction(Sky), NAME_None, EUserInterfaceActionType::RadioButton);
		}
		return Menu.MakeWidget();
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeVariableNotice(const FVariable& Variable)
	{
		using namespace PanelImpl;
		const FVariable* Shown = &Variable;
		return SNew(SBox)
			.Padding(FMargin(8.0f, 2.0f, 8.0f, 4.0f))
			.Visibility_Lambda([Shown] { return ReadVariable(*Shown).bOverrides ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				MakeNotice(FAppStyle::Get().GetBrush("Icons.WarningWithColor"),
					TAttribute<FText>::CreateLambda([Shown]
					{
						const FVariableState State = ReadVariable(*Shown);
						return FText::Format(LOCTEXT("VariableNotice", "{0} is {1} (set by {2}): {3}."), FText::FromString(Shown->Name), FText::FromString(State.Value),
							FText::FromString(State.SetBy), Shown->Effect);
					}),
					EVisibility::Visible,
					SNew(SButton)
					.Text(LOCTEXT("Restore", "Restore"))
					.ToolTipText(LOCTEXT("RestoreTip", "Puts this console variable back to its default, so the settings on this card take effect."))
					.OnClicked_Lambda([Shown]
					{
						const FOutcome Outcome = RestoreVariable(*Shown);
						GEditor->RedrawLevelEditingViewports();
						EditorUI::Notify(Outcome.Message, Outcome.bOk, 10.0f);
						return FReply::Handled();
					}))
			];
	}

	TSharedPtr<IDetailsView> SDreamTuningPanel::MakePartView(TSharedRef<FCardView> Card, int32 PartIndex, bool bAdvanced)
	{
		const FPart& Part = Card->Card->Parts[PartIndex];
		FDetailsViewArgs ViewArgs;
		ViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		ViewArgs.ViewIdentifier = FName(*FString::Printf(TEXT("DreamWorldPanel%s%d%s"), *Card->Card->Member.ToString(), PartIndex, bAdvanced ? TEXT("Advanced") : TEXT("")));
		ViewArgs.bUpdatesFromSelection = false;
		ViewArgs.bLockable = false;
		ViewArgs.bAllowSearch = false;
		ViewArgs.bHideSelectionTip = true;
		ViewArgs.bShowOptions = false;
		ViewArgs.bShowHeaders = false;
		ViewArgs.bShowObjectLabel = false;
		ViewArgs.bShowPropertyMatrixButton = false;
		ViewArgs.bShowModifiedPropertiesOption = false;
		ViewArgs.bAllowFavoriteSystem = false;
		ViewArgs.bShowScrollBar = false;
		// (Wide enough for the star beside the arrow that resets a setting.)
		ViewArgs.RightColumnMinWidth = 52.0f;
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedRef<IDetailsView> View = PropertyEditor.CreateDetailView(ViewArgs);

		const TWeakPtr<SDreamTuningPanel> WeakPanel = SharedThis(this);
		const TWeakPtr<FCardView> WeakCard = Card;
		// The members of the owner the part's settings are under: the first of its struct's path, or the settings.
		TSet<FName> Roots;
		if (!Part.Struct.IsEmpty())
		{
			FString First = Part.Struct;
			Part.Struct.Split(TEXT("."), &First, nullptr);
			Roots.Add(FName(*First));
		}
		else
		{
			Roots.Append(Part.All());
		}
		View->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda([Roots](const FPropertyAndParent& Property)
		{
			const FName Root = Property.ParentProperties.IsEmpty() ? Property.Property.GetFName() : Property.ParentProperties.Last()->GetFName();
			return Roots.Contains(Root);
		}));
		// This stops every way of editing (a value, resetting, pasting); a read-only delegate lets a paste through.
		const FPart* Edited = &Part;
		View->SetIsPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled::CreateLambda([WeakPanel, Edited]
		{
			const TSharedPtr<SDreamTuningPanel> Pinned = WeakPanel.Pin();
			return Pinned && Pinned->IsEditingEnabled(*Edited);
		}));
		View->RegisterInstancedCustomPropertyLayout(const_cast<UClass*>(Part.OwnerClass()), FOnGetDetailCustomizationInstance::CreateLambda([WeakPanel, WeakCard, PartIndex, bAdvanced]() -> TSharedRef<IDetailCustomization>
		{
			return MakeShared<FCardLayout>(WeakPanel, WeakCard, PartIndex, bAdvanced);
		}));
		View->OnFinishedChangingProperties().AddLambda([WeakPanel, Edited](const FPropertyChangedEvent&)
		{
			const TSharedPtr<SDreamTuningPanel> Pinned = WeakPanel.Pin();
			if (Pinned && Edited->Layer == ELayer::Project)
			{
				if (UObject* Settings = Pinned->GetModel().GetOwner(*Edited))
				{
					Pinned->GetModel().SaveSettings(*Settings);
				}
			}
			GEditor->RedrawLevelEditingViewports();
		});
		return View;
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeLookMenu()
	{
		FMenuBuilder Menu(true, nullptr);
		const TWeakPtr<SDreamTuningPanel> WeakPanel = SharedThis(this);
		auto AddLook = [&Menu, WeakPanel](EDreamSkyCloudLook Look, const FText& Name)
		{
			Menu.AddMenuEntry(Name, FText::GetEmpty(), FSlateIcon(), FUIAction(
				FExecuteAction::CreateLambda([WeakPanel, Look]
				{
					if (const TSharedPtr<SDreamTuningPanel> Panel = WeakPanel.Pin())
					{
						Panel->Model->SetCloudLook(Panel->Target, Look);
						Panel->ShowCards(false);
						GEditor->RedrawLevelEditingViewports();
					}
				}),
				FCanExecuteAction::CreateLambda([WeakPanel]
				{
					const TSharedPtr<SDreamTuningPanel> Panel = WeakPanel.Pin();
					FPart Level;
					Level.Layer = ELayer::Level;
					return Panel && Panel->IsEditingEnabled(Level);
				}),
				FIsActionChecked::CreateLambda([WeakPanel, Look]
				{
					const TSharedPtr<SDreamTuningPanel> Panel = WeakPanel.Pin();
					return Panel && Panel->Model->GetCloudLook() == Look;
				})), NAME_None, EUserInterfaceActionType::RadioButton);
		};
		AddLook(EDreamSkyCloudLook::Toon, LOCTEXT("LookToon", "Toon"));
		AddLook(EDreamSkyCloudLook::Realistic, LOCTEXT("LookRealistic", "Realistic"));
		AddLook(EDreamSkyCloudLook::Painted, LOCTEXT("LookPainted", "Painted"));
		return Menu.MakeWidget();
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeCardTitle(TSharedRef<FCardView> Card)
	{
		using namespace PanelImpl;
		static const FSlateRoundedBoxBrush TagBrush(FStyleColors::Transparent, 4.0f, FStyleColors::Hover2, 1.0f);
		const FCard* Shown = Card->Card;
		const FName Member = Shown->Member;

		TSharedRef<SHorizontalBox> Title = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ContentPadding(FMargin(4.0f, 3.0f))
				.IsEnabled_Lambda([this] { return !Filter.IsActive(); })
				.ToolTipText(LOCTEXT("FoldTip", "Folds the card down to its title, or opens it again. While a search or a filter is on, every card is open."))
				.OnClicked_Lambda([this, Shown]
				{
					SetCardCollapsed(Shown->Member, !Model->IsCollapsed(*Shown));
					return FReply::Handled();
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						SNew(SImage)
						.ColorAndOpacity(FSlateColor::UseForeground())
						.Image_Lambda([this, Member]
						{
							return FAppStyle::Get().GetBrush(IsCardOpen(Member) ? "TreeArrow_Expanded" : "TreeArrow_Collapsed");
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11)).Text(Shown->Title)
					]
				]
			];
		if (Shown->bLookMenu)
		{
			Title->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				MakeComboButton(TAttribute<FText>::CreateLambda([this]
					{
						const TOptional<EDreamSkyCloudLook> Look = Model->GetCloudLook();
						switch (Look.Get(EDreamSkyCloudLook::Toon))
						{
						case EDreamSkyCloudLook::Realistic: return LOCTEXT("LookRealistic", "Realistic");
						case EDreamSkyCloudLook::Painted: return LOCTEXT("LookPainted", "Painted");
						default: return LOCTEXT("LookToon", "Toon");
						}
					}),
					LOCTEXT("CardLookTip", "The Dream Sky's Cloud Look, saved with the level: the card shows that look's settings. The Cloud Look over the cards changes it only for this session."),
					FOnGetContent::CreateSP(this, &SDreamTuningPanel::MakeLookMenu))
			];
			Title->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(6.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.ColorAndOpacity(FStyleColors::Warning)
				.ToolTipText(LOCTEXT("SessionLookTip", "The Cloud Look over the cards draws the clouds another way this session; the card shows the settings of the look on screen."))
				.Visibility_Lambda([this] { return Model->GetShownCloudLook() != Model->GetCloudLook() ? EVisibility::Visible : EVisibility::Collapsed; })
				.Text(LOCTEXT("SessionLook", "(another look this session)"))
			];
		}
		Title->AddSlot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(8.0f, 0.0f)
		[
			SNew(STextBlock)
			.Font(IDetailLayoutBuilder::GetDetailFont())
			.ToolTipText(LOCTEXT("StateTip", "Whether the effect is on in the style. Its other conditions, such as the weather, still apply."))
			.Text_Lambda([this, Shown]
			{
				const TOptional<bool> On = Model->IsOn(*Shown);
				return !On.IsSet() ? FText::GetEmpty() : On.GetValue() ? LOCTEXT("On", "On") : LOCTEXT("Off", "Off");
			})
			.ColorAndOpacity_Lambda([this, Shown]
			{
				return Model->IsOn(*Shown).Get(false) ? FSlateColor(FStyleColors::AccentGreen) : FSlateColor::UseSubduedForeground();
			})
		];
		if (Shown->HasOverrides())
		{
			Title->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(SCheckBox)
				.Style(FAppStyle::Get(), "DetailsView.SectionButton")
				.ToolTipText(LOCTEXT("OverridesTip", "Shows this level's overrides of the card's settings, kept on the Dream Sky. Each one takes effect only while its own box is ticked. The number is how many are."))
				.IsChecked_Lambda([this, Shown] { return Model->AreOverridesShown(*Shown) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this, Shown](ECheckBoxState State)
				{
					Model->SetOverridesShown(*Shown, State == ECheckBoxState::Checked);
					ShowCards(false);
				})
				[
					SNew(STextBlock)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.Text_Lambda([this, Shown]
					{
						const int32 Count = Model->CountOverrides(*Shown);
						return Count > 0 ? FText::Format(LOCTEXT("OverridesCount", "Override in This Level ({0})"), FText::AsNumber(Count)) : LOCTEXT("Overrides", "Override in This Level");
					})
				]
			];
		}
		for (const ELayer Layer : Shown->GetLayers())
		{
			Title->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(SBorder)
				.BorderImage(&TagBrush)
				.Padding(FMargin(6.0f, 1.0f))
				.ToolTipText_Lambda([this, Layer]
				{
					if (Layer != ELayer::Style)
					{
						return LayerToolTip(Layer);
					}
					const UDreamSkyStyle* Style = Model->GetStyle();
					return FText::Format(LOCTEXT("StyleTagTip", "Saved in the sky's style ({0}). Every sky with this style shares these settings, and Dream World Configs do not hold them."),
						Style && !Style->IsTemplate() ? FText::FromString(Style->GetPathName()) : LOCTEXT("DefaultStyle", "None (plugin default)"));
				})
				[
					SNew(STextBlock)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.ColorAndOpacity(Layer == ELayer::Project ? FSlateColor(FStyleColors::Warning) : FSlateColor::UseSubduedForeground())
					.Text(LayerName(Layer))
				]
			];
		}
		return Title;
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeCard(TSharedRef<FCardView> Card)
	{
		using namespace PanelImpl;
		static const FSlateRoundedBoxBrush CardBrush(FStyleColors::Header, 6.0f, FStyleColors::Hover, 1.0f);

		const FCard* Shown = Card->Card;
		const FName Member = Shown->Member;
		TSharedRef<SVerticalBox> Notices = SNew(SVerticalBox);
		if (Shown->IsDirected())
		{
			Notices->AddSlot().AutoHeight().Padding(FMargin(8.0f, 2.0f, 8.0f, 4.0f))
			[
				MakeWhy(Member)
			];
		}
		for (const FVariable& Variable : Shown->Variables)
		{
			Notices->AddSlot().AutoHeight()
			[
				MakeVariableNotice(Variable)
			];
		}
		if (Shown->GetLayers().Contains(ELayer::Project))
		{
			Notices->AddSlot().AutoHeight().Padding(FMargin(8.0f, 2.0f, 8.0f, 4.0f))
			[
				MakeNotice(FAppStyle::Get().GetBrush("Icons.Info"), LOCTEXT("ProjectNotice", "Some of these are project settings: they change the whole project and are written to DefaultGame.ini at once."),
					TAttribute<EVisibility>::CreateLambda([this, Card]
					{
						for (int32 Index = 0; Index < Card->Parts.Num(); ++Index)
						{
							if (Card->Card->Parts[Index].Layer == ELayer::Project && !Card->Parts[Index].Shown.IsEmpty())
							{
								return EVisibility::Visible;
							}
						}
						return EVisibility::Collapsed;
					}))
			];
		}
		TSharedRef<SVerticalBox> Views = SNew(SVerticalBox);
		const TWeakPtr<FCardView> WeakCard = Card;
		auto AddView = [&Views, WeakCard](int32 Index, bool bAdvanced, const TSharedRef<IDetailsView>& View)
		{
			Views->AddSlot().AutoHeight()
			[
				SNew(SBox)
				.Visibility_Lambda([WeakCard, Index, bAdvanced]
				{
					const TSharedPtr<FCardView> Pinned = WeakCard.Pin();
					const bool bShown = Pinned && (!bAdvanced || Pinned->bAdvancedOpen) && !Pinned->RowsOf(Index, bAdvanced).IsEmpty();
					return bShown ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					View
				]
			];
		};
		// The parts' common settings, then the card's one Advanced over all of their advanced ones (folded), then the
		// level's overrides.
		for (int32 Index = 0; Index < Shown->Parts.Num(); ++Index)
		{
			if (!Shown->Parts[Index].bOverrides)
			{
				Card->Parts[Index].View = MakePartView(Card, Index, false);
				AddView(Index, false, Card->Parts[Index].View.ToSharedRef());
			}
		}
		Views->AddSlot().AutoHeight()
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "NoBorder")
			.ContentPadding(FMargin(6.0f, 4.0f))
			.ToolTipText(LOCTEXT("AdvancedTip", "The card's less used settings, of every place they are saved in"))
			.Visibility_Lambda([WeakCard]
			{
				const TSharedPtr<FCardView> Pinned = WeakCard.Pin();
				return Pinned && Pinned->HasAdvanced() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			.OnClicked_Lambda([WeakCard]
			{
				if (const TSharedPtr<FCardView> Pinned = WeakCard.Pin())
				{
					Pinned->bAdvancedOpen = !Pinned->bAdvancedOpen;
				}
				return FReply::Handled();
			})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SImage)
					.ColorAndOpacity(FSlateColor::UseForeground())
					.Image_Lambda([WeakCard]
					{
						const TSharedPtr<FCardView> Pinned = WeakCard.Pin();
						return FAppStyle::Get().GetBrush(Pinned && Pinned->bAdvancedOpen ? "TreeArrow_Expanded" : "TreeArrow_Collapsed");
					})
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(LOCTEXT("Advanced", "Advanced"))
				]
			]
		];
		for (int32 Index = 0; Index < Shown->Parts.Num(); ++Index)
		{
			if (!Shown->Parts[Index].bOverrides)
			{
				Card->Parts[Index].AdvancedView = MakePartView(Card, Index, true);
				AddView(Index, true, Card->Parts[Index].AdvancedView.ToSharedRef());
			}
		}
		bool bOverridesTitled = false;
		for (int32 Index = 0; Index < Shown->Parts.Num(); ++Index)
		{
			const FPart& Part = Shown->Parts[Index];
			if (!Part.bOverrides)
			{
				continue;
			}
			Card->Parts[Index].View = MakePartView(Card, Index, false);
			if (!bOverridesTitled)
			{
				// (Once, over the first of them shown.)
				bOverridesTitled = true;
				Views->AddSlot().AutoHeight().Padding(FMargin(10.0f, 6.0f, 8.0f, 2.0f))
				[
					SNew(STextBlock)
					.Font(IDetailLayoutBuilder::GetDetailFontBold())
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Visibility_Lambda([WeakCard]
					{
						const TSharedPtr<FCardView> Pinned = WeakCard.Pin();
						bool bAny = false;
						for (int32 Each = 0; Pinned && Each < Pinned->Parts.Num(); ++Each)
						{
							bAny |= Pinned->Card->Parts[Each].bOverrides && !Pinned->Parts[Each].Shown.IsEmpty();
						}
						return bAny ? EVisibility::Visible : EVisibility::Collapsed;
					})
					.Text_Lambda([this]
					{
						const ADreamSky* Sky = Model->GetSky();
						return FText::Format(LOCTEXT("OverridesTitle", "Overrides in this level ({0}): ticked ones replace the style's"), Sky ? FText::FromString(Sky->GetActorLabel()) : FText::GetEmpty());
					})
				];
			}
			Views->AddSlot().AutoHeight()
			[
				SNew(SBox)
				.Visibility_Lambda([WeakCard, Index]
				{
					const TSharedPtr<FCardView> Pinned = WeakCard.Pin();
					return Pinned && !Pinned->Parts[Index].Shown.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
				})
				[
					Card->Parts[Index].View.ToSharedRef()
				]
			];
		}
		return SNew(SBorder)
			.BorderImage(&CardBrush)
			.Padding(FMargin(1.0f, 1.0f, 1.0f, 5.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(4.0f, 4.0f, 8.0f, 4.0f)
				[
					MakeCardTitle(Card)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SVerticalBox)
					.Visibility_Lambda([this, Member] { return IsCardOpen(Member) ? EVisibility::Visible : EVisibility::Collapsed; })
					+ SVerticalBox::Slot().AutoHeight()
					[
						Notices
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						Views
					]
				]
			];
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeDirectingPage()
	{
		static const FSlateRoundedBoxBrush PageBrush(FStyleColors::Header, 6.0f, FStyleColors::Hover, 1.0f);
		FDetailsViewArgs ViewArgs;
		ViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		ViewArgs.ViewIdentifier = TEXT("DreamWorldPanelDirecting");
		ViewArgs.bUpdatesFromSelection = false;
		ViewArgs.bLockable = false;
		ViewArgs.bAllowSearch = false;
		ViewArgs.bHideSelectionTip = true;
		ViewArgs.bShowOptions = false;
		ViewArgs.bShowHeaders = false;
		ViewArgs.bShowObjectLabel = false;
		ViewArgs.bShowPropertyMatrixButton = false;
		ViewArgs.bShowModifiedPropertiesOption = false;
		ViewArgs.bAllowFavoriteSystem = false;
		ViewArgs.bShowScrollBar = false;
		ViewArgs.RightColumnMinWidth = 52.0f;
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		DirectingView = PropertyEditor.CreateDetailView(ViewArgs);

		// The members of the style the directings are under.
		TSet<FName> Roots;
		for (const FCard& Card : GetCards())
		{
			if (Card.IsDirected())
			{
				FString First = Card.Parts[0].Struct;
				Card.Parts[0].Struct.Split(TEXT("."), &First, nullptr);
				Roots.Add(First.IsEmpty() ? Card.Directing : FName(*First));
			}
		}
		DirectingView->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda([Roots](const FPropertyAndParent& Property)
		{
			const FName Root = Property.ParentProperties.IsEmpty() ? Property.Property.GetFName() : Property.ParentProperties.Last()->GetFName();
			return Roots.Contains(Root);
		}));
		const TWeakPtr<SDreamTuningPanel> WeakPanel = SharedThis(this);
		DirectingView->SetIsPropertyEditingEnabledDelegate(FIsPropertyEditingEnabled::CreateLambda([WeakPanel]
		{
			const TSharedPtr<SDreamTuningPanel> Pinned = WeakPanel.Pin();
			return Pinned && Pinned->IsEditingEnabled();
		}));
		DirectingView->RegisterInstancedCustomPropertyLayout(UDreamSkyStyle::StaticClass(), FOnGetDetailCustomizationInstance::CreateLambda([WeakPanel]() -> TSharedRef<IDetailCustomization>
		{
			return MakeShared<FDirectingLayout>(WeakPanel);
		}));
		DirectingView->OnFinishedChangingProperties().AddLambda([](const FPropertyChangedEvent&)
		{
			GEditor->RedrawLevelEditingViewports();
		});

		return SNew(SBorder)
			.BorderImage(&PageBrush)
			.Padding(FMargin(1.0f, 1.0f, 1.0f, 5.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(10.0f, 6.0f, 8.0f, 2.0f)
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11)).Text(CategoryName(ECategory::Directing))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(10.0f, 0.0f, 8.0f, 6.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(LOCTEXT("DirectingNote", "How far each effect of the sky keeps to the world, a tier each: Realistic as the world has it, Enhanced more readily, Artistic as the picture asks for it, Custom as its fields are set. This page only gathers them: each tier is kept with its effect, whose card shows its fields."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					DirectingView.ToSharedRef()
				]
			];
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeMomentsPage()
	{
		static const FSlateRoundedBoxBrush PageBrush(FStyleColors::Header, 6.0f, FStyleColors::Hover, 1.0f);
		auto Line = [](TAttribute<FText> Text, bool bSubdued)
		{
			return SNew(STextBlock)
				.AutoWrapText(true)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.ColorAndOpacity(bSubdued ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground())
				.Text(MoveTemp(Text));
		};
		return SNew(SBorder)
			.BorderImage(&PageBrush)
			.Padding(FMargin(10.0f, 6.0f, 8.0f, 8.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 2.0f)
				[
					SNew(STextBlock).Font(FCoreStyle::GetDefaultFontStyle("Bold", 11)).Text(CategoryName(ECategory::Moments))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					Line(LOCTEXT("MomentsNote", "What the sky's moments do now: the sky modifiers in effect, as the sky's last update has them, and where they hold the sun. A modifier's own settings are on its asset; play it there with Preview in the Editor."), true)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					Line(TAttribute<FText>::CreateSP(this, &SDreamTuningPanel::DescribeSun), false)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					Line(TAttribute<FText>::CreateSP(this, &SDreamTuningPanel::DescribeSunWays), false)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 8.0f)
				[
					SunWays::MakeCompass(TAttribute<const UDreamWorldSubsystem*>::CreateLambda([this]
					{
						UWorld* World = Model->GetWorld();
						return World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
					}))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					Line(TAttribute<FText>::CreateSP(this, &SDreamTuningPanel::DescribeMoments), false)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SAssignNew(MomentRows, SVerticalBox)
				]
			];
	}

	FText SDreamTuningPanel::DescribeSun() const
	{
		UWorld* World = Model->GetWorld();
		const UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
		if (!Clock || !GetSkySubsystem())
		{
			return LOCTEXT("MomentsNoSky", "The sky is not in charge in this level, or has not been updated yet.");
		}
		const FDreamCelestialState& Celestial = Clock->GetCelestial();
		const FText Azimuth = FText::AsNumber(FMath::RoundToInt(Celestial.SunAzimuth));
		const FText Elevation = FText::AsNumber(FMath::RoundToInt(Celestial.SunElevation));
		if (!Clock->GetSunPin().IsSet())
		{
			return FText::Format(LOCTEXT("MomentsSunClock", "The sun: where the clock has it ({0}° from north, {1}° up)."), Azimuth, Elevation);
		}
		static const FName SunPlacePause(TEXT("DreamSky.SunPlace"));
		return Clock->IsPausedBy(SunPlacePause)
			? FText::Format(LOCTEXT("MomentsSunHeldStill", "The sun: held in place by a moment ({0}° from north, {1}° up); the clock stands still while it is."), Azimuth, Elevation)
			: FText::Format(LOCTEXT("MomentsSunHeld", "The sun: held in place by a moment ({0}° from north, {1}° up); the clock runs on."), Azimuth, Elevation);
	}

	FText SDreamTuningPanel::DescribeSunWays() const
	{
		UWorld* World = Model->GetWorld();
		const UDreamWorldSubsystem* Clock = World ? World->GetSubsystem<UDreamWorldSubsystem>() : nullptr;
		return Clock && GetSkySubsystem() ? SunWays::Describe(*Clock, GetSkySubsystem()) : FText::GetEmpty();
	}

	/** Who holds an entry of the sky's modifier stack, in words. */
	static FText MomentSourceName(EDreamSkyModifierSource Source)
	{
		switch (Source)
		{
		case EDreamSkyModifierSource::Script: return LOCTEXT("MomentSourceScript", "Script");
		case EDreamSkyModifierSource::Weather: return LOCTEXT("MomentSourceWeather", "Weather");
		case EDreamSkyModifierSource::Condition: return LOCTEXT("MomentSourceCondition", "Sky Condition");
		case EDreamSkyModifierSource::Region: return LOCTEXT("MomentSourceRegion", "Region");
		case EDreamSkyModifierSource::Sequence: return LOCTEXT("MomentSourceSequence", "Sequence");
		default: return FText::GetEmpty();
		}
	}

	/** Where an entry is in its fade, and how long it still holds. */
	static FText MomentFadeText(const FDreamSkyModifierView& View)
	{
		switch (View.Fade)
		{
		case EDreamSkyModifierFade::FadingIn: return LOCTEXT("MomentFadingIn", "fading in");
		case EDreamSkyModifierFade::FadingOut: return LOCTEXT("MomentFadingOut", "fading out");
		case EDreamSkyModifierFade::Driven: return LOCTEXT("MomentDriven", "set by its source");
		default:
			if (View.HoldFor > 0.0f)
			{
				FNumberFormattingOptions OneDecimal;
				OneDecimal.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
				return FText::Format(LOCTEXT("MomentHolds", "holds {0} s more"), FText::AsNumber(FMath::Max(0.0f, View.HoldFor - View.Held), &OneDecimal));
			}
			return View.Source == EDreamSkyModifierSource::Script ? LOCTEXT("MomentHoldsUntil", "holds until removed") : LOCTEXT("MomentIn", "in");
		}
	}

	/** The entry of the stack for a modifier held by a source, as it stands now. */
	static TOptional<FDreamSkyModifierView> FindMomentEntry(const UDreamSkySubsystem* Sky, const UDreamSkyModifier* Modifier, uint8 Source)
	{
		if (Sky && Modifier)
		{
			for (const FDreamSkyModifierView& View : Sky->GetModifierStack())
			{
				if (View.Modifier == Modifier && uint8(View.Source) == Source)
				{
					return View;
				}
			}
		}
		return {};
	}

	FText SDreamTuningPanel::DescribeChanges(const UDreamSkyModifier& Modifier)
	{
		const FDreamSkyModifierSettings& Settings = Modifier.Settings;
		const FText Separator = LOCTEXT("MomentChangesSeparator", " · ");
		TArray<FText> Parts;
		TArray<FText> Values;
		for (TFieldIterator<FProperty> It(FDreamSkyModifierSettings::StaticStruct()); It; ++It)
		{
			const FBoolProperty* Switch = FindOverrideSwitch(**It);
			if (Switch && It->GetFName() != GET_MEMBER_NAME_CHECKED(FDreamSkyModifierSettings, SunPlace) && It->GetFName() != GET_MEMBER_NAME_CHECKED(FDreamSkyModifierSettings, SunSplit)
				&& Switch->GetPropertyValue_InContainer(&Settings))
			{
				Values.Add(It->GetDisplayNameText());
			}
		}
		if (!Values.IsEmpty())
		{
			const int32 Named = FMath::Min(Values.Num(), 4);
			const TArray<FText> First(Values.GetData(), Named);
			const FText List = FText::Join(LOCTEXT("MomentValuesSeparator", ", "), First);
			Parts.Add(Values.Num() > Named ? FText::Format(LOCTEXT("MomentValuesMore", "{0} and {1} more"), List, Values.Num() - Named) : List);
		}
		for (const FDreamSkyDirectingOverride& Over : Settings.Directing)
		{
			Parts.Add(FText::Format(LOCTEXT("MomentChangesTier", "{0}: {1} tier"), UEnum::GetDisplayValueAsText(Over.Effect), UEnum::GetDisplayValueAsText(Over.Directing.Mode)));
		}
		for (const FDreamSkyLayerLookOverride& Over : Settings.Looks)
		{
			Parts.Add(FText::Format(LOCTEXT("MomentChangesLook", "{0} look: {1}"), UEnum::GetDisplayValueAsText(Over.Layer), UEnum::GetDisplayValueAsText(Over.Look)));
		}
		if (Settings.bOverride_SunPlace)
		{
			const FText Azimuth = FText::AsNumber(FMath::RoundToInt(Settings.SunPlace.Azimuth));
			const FText Elevation = FText::AsNumber(FMath::RoundToInt(Settings.SunPlace.Elevation));
			Parts.Add(Settings.SunPlace.Frame == EDreamSkySunFrame::FromView
				? FText::Format(LOCTEXT("MomentChangesSunView", "holds the sun {0}° from the view, {1}° up"), Azimuth, Elevation)
				: FText::Format(LOCTEXT("MomentChangesSun", "holds the sun {0}° from north, {1}° up"), Azimuth, Elevation));
			if (Modifier.bPauseClock)
			{
				Parts.Add(LOCTEXT("MomentChangesClock", "stops the clock"));
			}
		}
		if (Settings.bOverride_SunSplit && !SunWays::DescribeSplit(Settings.SunSplit).IsEmpty())
		{
			Parts.Add(SunWays::DescribeSplit(Settings.SunSplit));
		}
		if (Modifier.bUsePostProcess)
		{
			Parts.Add(LOCTEXT("MomentChangesPost", "post process"));
		}
		return Parts.IsEmpty() ? LOCTEXT("MomentChangesNothing", "changes nothing") : FText::Join(Separator, Parts);
	}

	bool SDreamTuningPanel::Locate(const UDreamSkyModifier* Modifier)
	{
		if (!Modifier || !Modifier->IsAsset() || !GEditor)
		{
			return false;
		}
		TArray<UObject*> Objects = { const_cast<UDreamSkyModifier*>(Modifier) };
		GEditor->SyncBrowserToObjects(Objects);
		return true;
	}

	FText SDreamTuningPanel::DescribeMoments() const
	{
		const UDreamSkySubsystem* Sky = GetSkySubsystem();
		const int32 Count = Sky ? Sky->GetModifierStack().Num() : 0;
		return Count == 0 ? LOCTEXT("MomentsNone", "No moment is in effect now.")
			: FText::Format(LOCTEXT("MomentsCount", "{0} in effect now, in the order they go on (the last on top):"), Count);
	}

	TArray<FText> SDreamTuningPanel::DescribeStackRows() const
	{
		TArray<FText> Rows;
		const UDreamSkySubsystem* Sky = GetSkySubsystem();
		for (const FDreamSkyModifierView& View : Sky ? Sky->GetModifierStack() : TArray<FDreamSkyModifierView>())
		{
			if (View.Modifier)
			{
				Rows.Add(FText::Format(LOCTEXT("MomentRow", "{0} · {1} · priority {2} · {3} · {4} · {5}"), FText::FromName(View.Modifier->GetFName()), MomentSourceName(View.Source),
					View.Priority, FText::AsPercent(View.Alpha), MomentFadeText(View), DescribeChanges(*View.Modifier)));
			}
		}
		return Rows;
	}

	FText SDreamTuningPanel::DescribeLayerLook(EDreamSkyLayer Layer) const
	{
		const UDreamSkySubsystem* Sky = GetSkySubsystem();
		const FName Moment = Sky && Layer < EDreamSkyLayer::Num ? Sky->GetLayerLookMoment(Layer) : NAME_None;
		// (A dissolve shows whoever set it: a moment fading in, or one gone, the style's look coming back.)
		const FText Dissolve = Sky ? Moments::DescribeDissolve(*Sky, Layer) : FText::GetEmpty();
		if (Moment.IsNone())
		{
			return Dissolve;
		}
		// In the words of the card's own choices (EDreamSkyLayerLook), which are translated with the settings.
		const FText Now = FText::Format(LOCTEXT("LookFromMoment", "Now {0}, from the moment {1}"), UEnum::GetDisplayValueAsText(Sky->GetLayerLook(Layer)), FText::FromName(Moment));
		return Dissolve.IsEmpty() ? Now : FText::Format(LOCTEXT("LookFromMomentDissolving", "{0}. {1}"), Now, Dissolve);
	}

	void SDreamTuningPanel::RefreshMomentRows()
	{
		if (!MomentRows)
		{
			return;
		}
		const UDreamSkySubsystem* Sky = GetSkySubsystem();
		TArray<TPair<TWeakObjectPtr<UDreamSkyModifier>, uint8>> Now;
		for (const FDreamSkyModifierView& View : Sky ? Sky->GetModifierStack() : TArray<FDreamSkyModifierView>())
		{
			Now.Emplace(View.Modifier.Get(), uint8(View.Source));
		}
		if (Now == ShownStack && MomentRows->NumSlots() == Now.Num())
		{
			return;
		}
		ShownStack = MoveTemp(Now);
		MomentRows->ClearChildren();
		for (const TPair<TWeakObjectPtr<UDreamSkyModifier>, uint8>& Entry : ShownStack)
		{
			MomentRows->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 4.0f)
			[
				MakeMomentRow(Entry.Key, Entry.Value)
			];
		}
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeMomentRow(TWeakObjectPtr<UDreamSkyModifier> Modifier, uint8 Source)
	{
		static const FSlateRoundedBoxBrush RowBrush(FStyleColors::Recessed, 4.0f);
		const TWeakPtr<SDreamTuningPanel> Weak = SharedThis(this);
		auto Entry = [Weak, Modifier, Source]() -> TOptional<FDreamSkyModifierView>
		{
			const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
			return Pinned ? FindMomentEntry(Pinned->GetSkySubsystem(), Modifier.Get(), Source) : TOptional<FDreamSkyModifierView>();
		};
		const FText Name = Modifier.IsValid() ? FText::FromName(Modifier->GetFName()) : FText::GetEmpty();
		auto Cell = [](TAttribute<FText> Text)
		{
			return SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(MoveTemp(Text));
		};
		return SNew(SBorder)
			.BorderImage(&RowBrush)
			.Padding(FMargin(8.0f, 4.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFontBold()).Text(Name)
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
					[
						Cell(MomentSourceName(EDreamSkyModifierSource(Source)))
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
					[
						Cell(TAttribute<FText>::CreateLambda([Entry]
						{
							const TOptional<FDreamSkyModifierView> View = Entry();
							return View ? FText::Format(LOCTEXT("MomentPriority", "Priority {0}"), View->Priority) : FText::GetEmpty();
						}))
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SBox).WidthOverride(90.0f)
						[
							SNew(SProgressBar).Percent_Lambda([Entry]
							{
								const TOptional<FDreamSkyModifierView> View = Entry();
								return TOptional<float>(View ? View->Alpha : 0.0f);
							})
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(42.0f)
						[
							Cell(TAttribute<FText>::CreateLambda([Entry]
							{
								const TOptional<FDreamSkyModifierView> View = Entry();
								return View ? FText::AsPercent(View->Alpha) : FText::GetEmpty();
							}))
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f)
					[
						SNew(SBox).MinDesiredWidth(110.0f)
						[
							Cell(TAttribute<FText>::CreateLambda([Entry]
							{
								const TOptional<FDreamSkyModifierView> View = Entry();
								return View ? MomentFadeText(*View) : FText::GetEmpty();
							}))
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SButton)
						.Text(LOCTEXT("MomentLocate", "Locate"))
						.ToolTipText(LOCTEXT("MomentLocateTip", "Shows its asset in the Content Browser (one made while the game runs has none)."))
						.IsEnabled_Lambda([Modifier] { return Modifier.IsValid() && Modifier->IsAsset(); })
						.OnClicked_Lambda([Modifier]
						{
							Locate(Modifier.Get());
							return FReply::Handled();
						})
					]
					// (A region's: the volume that brings it, in the level.)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.Visibility(EDreamSkyModifierSource(Source) == EDreamSkyModifierSource::Region ? EVisibility::Visible : EVisibility::Collapsed)
						.Text(LOCTEXT("MomentInScene", "In the Scene"))
						.ToolTipText(LOCTEXT("MomentInSceneTip", "Selects the moment volume that brings it (each, where several do) and moves the viewports to it."))
						.IsEnabled_Lambda([Weak, Modifier]
						{
							const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin();
							return Pinned && !Moments::VolumesOf(Pinned->Model->GetWorld(), Modifier.Get()).IsEmpty();
						})
						.OnClicked_Lambda([Weak, Modifier]
						{
							if (const TSharedPtr<SDreamTuningPanel> Pinned = Weak.Pin())
							{
								Moments::ShowVolumes(Pinned->Model->GetWorld(), Modifier.Get());
							}
							return FReply::Handled();
						})
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 2.0f, 0.0f, 0.0f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Font(IDetailLayoutBuilder::GetDetailFont())
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text_Lambda([Modifier] { return Modifier.IsValid() ? DescribeChanges(*Modifier) : FText::GetEmpty(); })
				]
			];
	}

	UDreamSkySubsystem* SDreamTuningPanel::GetSkySubsystem() const
	{
		UWorld* World = Model->GetWorld();
		const ADreamSky* Sky = Model->GetSky();
		return World && Sky && Sky == Model->GetSkyInCharge() ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
	}

	/** What held a directed effect back, in words: one of the shares the sky's update reckoned (FDreamSkyWhy). */
	static FText ReasonOf(EDreamSkyWhy Why, EDreamSkyDirected Effect, const FDreamSkyWhy& Record)
	{
		const bool bNight = Effect == EDreamSkyDirected::Aurora || Effect == EDreamSkyDirected::Meteors || Effect == EDreamSkyDirected::MilkyWay
			|| Effect == EDreamSkyDirected::LightPillars;
		switch (Why)
		{
		case EDreamSkyWhy::Switch:
			return Effect == EDreamSkyDirected::Eclipse
				? LOCTEXT("WhySwitchEclipse", "the date brings none: From Sun and Moon is off, the clock is not Realistic, or the moon is held elsewhere")
				: LOCTEXT("WhySwitch", "it is turned off, or its strength is 0");
		case EDreamSkyWhy::Forced: return LOCTEXT("WhyForced", "a console variable turns it off");
		case EDreamSkyWhy::Quality: return LOCTEXT("WhyQuality", "the sky's detail level (DreamSky.SkyDetail) leaves it out");
		case EDreamSkyWhy::Today: return LOCTEXT("WhyToday", "the day's draw of the rarer optics (Optics Days) did not bring it today");
		case EDreamSkyWhy::Hours:
			return Effect == EDreamSkyDirected::Noctilucent ? LOCTEXT("WhyHoursTwilight", "it is not the deep twilight (it keeps to its hours)")
				: bNight ?LOCTEXT("WhyHoursNight", "the sky is not dark yet (it keeps to its hours)")
				: LOCTEXT("WhyHoursLight", "the light is under the horizon (it keeps to its hours)");
		case EDreamSkyWhy::LightHigh: return LOCTEXT("WhyLightHigh", "the light stands too high: the bow's centre, opposite it, is too far under the horizon");
		case EDreamSkyWhy::LightNotLow: return LOCTEXT("WhyLightNotLow", "the light is not low enough, or has set too far");
		case EDreamSkyWhy::Rain:
			return Record.bRainOnMap ? LOCTEXT("WhyRainMap", "no rain or fog in the air at the view (rain further off goes by the weather map)")
				: LOCTEXT("WhyRain", "no rain or fog in the air");
		case EDreamSkyWhy::CloudsOnLight: return LOCTEXT("WhyCloudsOnLight", "clouds are in front of the light");
		case EDreamSkyWhy::HighCloud: return LOCTEXT("WhyHighCloud", "there is no sheet of high cloud");
		case EDreamSkyWhy::Ice: return LOCTEXT("WhyIce", "there is no ice in the air: no high cloud, cold fog or snow");
		case EDreamSkyWhy::Overcast: return LOCTEXT("WhyOvercast", "the overcast hides the light");
		case EDreamSkyWhy::Presence:
			return Effect == EDreamSkyDirected::Aurora ? LOCTEXT("WhyPresenceAurora", "the place has none: its latitude (or Artistic Presence)")
				: LOCTEXT("WhyPresence", "the sky's look has none of it now (a sky modifier)");
		case EDreamSkyWhy::NightThrough: return LOCTEXT("WhyNightThrough", "haze or cloud hides the night sky");
		case EDreamSkyWhy::Moonlight: return LOCTEXT("WhyMoonlight", "the moonlight washes it out");
		case EDreamSkyWhy::CityLight: return LOCTEXT("WhyCityLight", "city light washes it out");
		case EDreamSkyWhy::SkyBright: return LOCTEXT("WhySkyBright", "the sky is too bright for it: the style's star brightness is 0 now");
		case EDreamSkyWhy::BelowHorizon: return LOCTEXT("WhyBelowHorizon", "it is under the horizon");
		case EDreamSkyWhy::MoonByDay: return LOCTEXT("WhyMoonByDay", "the sun is up, and Moon by Day hides it");
		case EDreamSkyWhy::Phase: return LOCTEXT("WhyPhase", "little of it is lit (about new moon)");
		case EDreamSkyWhy::Fog: return LOCTEXT("WhyFog", "there is no fog to show it on");
		case EDreamSkyWhy::CloudsBelow: return LOCTEXT("WhyCloudsBelow", "there are no clouds below, or the view is not over their base");
		case EDreamSkyWhy::CleanAir: return LOCTEXT("WhyCleanAir", "the air is not clean enough (fog, dust, haze or cloud)");
		case EDreamSkyWhy::SeaHorizon: return LOCTEXT("WhySeaHorizon", "the sky has no sea horizon (Sea Horizon on the Dream Sky)");
		case EDreamSkyWhy::SunsetWindow: return LOCTEXT("WhySunsetWindow", "it is not the moment the sun's last or first sliver shows (and the clock has to be running)");
		case EDreamSkyWhy::EclipseNow: return LOCTEXT("WhyEclipseNow", "there is no eclipse now: when one comes stays the sun's and the moon's (or a sky modifier's), and no tier makes one");
		case EDreamSkyWhy::Covered: return LOCTEXT("WhyCovered", "too little of the sun is covered to darken the sky, or of the moon in the shadow to turn it copper");
		case EDreamSkyWhy::Totality: return LOCTEXT("WhyTotality", "it is not near totality: the corona and the stars come only then");
		case EDreamSkyWhy::AirHeat: return LOCTEXT("WhyAirHeat", "the air is not hot enough for the shimmer");
		case EDreamSkyWhy::GroundHeat: return LOCTEXT("WhyGroundHeat", "the ground is not hot enough for the mirage");
		case EDreamSkyWhy::ClearDry: return LOCTEXT("WhyClearDry", "cloud or rain: the heat's shimmer wants clear, dry air");
		case EDreamSkyWhy::SunHigh: return LOCTEXT("WhySunHigh", "the sun is not high enough to heat the air and the ground");
		case EDreamSkyWhy::GroundIce: return LOCTEXT("WhyGroundIce", "there is no ice near the ground: no cold fog or snow in the cold");
		default: return FText::GetEmpty();
		}
	}

	TArray<FText> SDreamTuningPanel::DescribeMoment(const FDreamSkyWhy& Record)
	{
		if (Record.Moment.IsNone())
		{
			return { LOCTEXT("WhyModified", "a sky modifier directs it now") };
		}
		const FText Name = FText::FromName(Record.Moment);
		const FText Share = FText::AsPercent(Record.MomentAlpha);
		TArray<FText> Parts;
		if (Record.bMomentTier)
		{
			Parts.Add(FText::Format(LOCTEXT("WhyMomentTier", "the moment {0} puts it in the {1} tier ({2} in)"), Name, UEnum::GetDisplayValueAsText(Record.MomentTier), Share));
		}
		if (Record.bMomentShows)
		{
			Parts.Add(FText::Format(LOCTEXT("WhyMomentShows", "the moment {0} makes it show whatever the world's conditions ({1} in)"), Name, Share));
		}
		if (Parts.IsEmpty())
		{
			Parts.Add(FText::Format(LOCTEXT("WhyMomentDirects", "the moment {0} directs it now ({1} in)"), Name, Share));
		}
		return Parts;
	}

	FText SDreamTuningPanel::DescribeWhy(FName Member) const
	{
		const FCard* Card = GetCards().FindByPredicate([Member](const FCard& Each) { return Each.Member == Member; });
		const EDreamSkyDirected Effect = Card ? EffectOf(*Card) : EDreamSkyDirected::Num;
		UDreamSkyStyle* Style = Model->GetStyle();
		const FDreamSkyDirecting* Directing = Style && Effect != EDreamSkyDirected::Num ? DirectingOf(*Style, *Card) : nullptr;
		if (!Directing)
		{
			return FText::GetEmpty();
		}
		const FText Tier = FText::Format(LOCTEXT("WhyTier", "Tier: {0}"), UEnum::GetDisplayValueAsText(Directing->Mode));
		const UDreamSkySubsystem* Sky = GetSkySubsystem();
		const FDreamSkyWhy* Record = Sky ? &Sky->GetWhy(Effect) : nullptr;
		if (!Record || !Record->bKnown)
		{
			return Tier;
		}
		TArray<FText> Parts = { Tier };
		if (Record->bModified)
		{
			Parts.Append(DescribeMoment(*Record));
		}
		if (Record->bPreview)
		{
			Parts.Add(LOCTEXT("WhyPreviewing", "previewing (not saved)"));
		}
		if (const FName Parted = SunWays::PartedBy(Sky); !Parted.IsNone())
		{
			Parts.Add(FText::Format(LOCTEXT("WhySunParted", "the sun's ways parted by {0} (see Moments)"), FText::FromName(Parted)));
		}
		const FText Head = FText::Join(LOCTEXT("WhyPartSeparator", " · "), Parts);
		if (Record->Shown >= 0.02f)
		{
			return Record->bThinCloudInShader ? FText::Format(LOCTEXT("WhyMayShow", "{0}. It may show now: it still needs thin cloud near the sun, which the shader finds."), Head)
				: Record->bLightsInShader ? FText::Format(LOCTEXT("WhyMayShowLights", "{0}. It may show now: it still needs bright lights in the picture, which the glare finds."), Head)
				: FText::Format(LOCTEXT("WhyShows", "{0}. Showing now."), Head);
		}
		// (Only what held it back on its own: where several each took some of it, no one reason is the reason.)
		TArray<FText> Reasons;
		for (int32 Index = 0; Index < int32(EDreamSkyWhy::Num); ++Index)
		{
			if (Record->Get(EDreamSkyWhy(Index)) < 0.05f)
			{
				Reasons.Add(ReasonOf(EDreamSkyWhy(Index), Effect, *Record));
			}
		}
		return Reasons.IsEmpty() ? FText::Format(LOCTEXT("WhyFaint", "{0}. Hardly showing now."), Head)
			: FText::Format(LOCTEXT("WhyNot", "{0}. Not showing now: {1}."), Head, FText::Join(LOCTEXT("WhyReasonSeparator", "; "), Reasons));
	}

	void SDreamTuningPanel::SetPreview(FName Member, bool bOn)
	{
		const FCard* Card = GetCards().FindByPredicate([Member](const FCard& Each) { return Each.Member == Member; });
		UDreamSkySubsystem* Sky = GetSkySubsystem();
		if (Card && Sky && EffectOf(*Card) != EDreamSkyDirected::Num)
		{
			Sky->SetPreview(EffectOf(*Card), bOn);
			GEditor->RedrawLevelEditingViewports();
		}
	}

	bool SDreamTuningPanel::IsPreviewing(FName Member) const
	{
		const FCard* Card = GetCards().FindByPredicate([Member](const FCard& Each) { return Each.Member == Member; });
		const UDreamSkySubsystem* Sky = GetSkySubsystem();
		return Card && Sky && Sky->IsPreviewing(EffectOf(*Card));
	}

	TSharedRef<SWidget> SDreamTuningPanel::MakeWhy(FName Member)
	{
		static const FSlateRoundedBoxBrush WhyBrush(FStyleColors::Recessed, 4.0f);
		return SNew(SBorder)
			.BorderImage(&WhyBrush)
			.Padding(FMargin(8.0f, 4.0f))
			.Visibility_Lambda([this, Member] { return DescribeWhy(Member).IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SImage)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Image(FAppStyle::Get().GetBrush("Icons.Visible"))
				]
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Text_Lambda([this, Member] { return DescribeWhy(Member); })
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
				[
					SNew(SCheckBox)
					.Style(FAppStyle::Get(), "ToggleButtonCheckbox")
					.ToolTipText(LOCTEXT("PreviewTip", "Shows it now as if the world allowed it: its conditions and its hours not asked, and, where it would be out of sight, placed as its Artistic tier places it. Only while this is on: nothing is saved, and closing the panel ends it. Its switch, the detail level and the sky's own brightness still hold."))
					// (Not for the eclipses: no tier makes one, so there is nothing to show before one comes.)
					.Visibility_Lambda([this, Member]
					{
						const FCard* Card = GetCards().FindByPredicate([Member](const FCard& Each) { return Each.Member == Member; });
						return GetSkySubsystem() && Card && EffectOf(*Card) != EDreamSkyDirected::Eclipse ? EVisibility::Visible : EVisibility::Collapsed;
					})
					.IsChecked_Lambda([this, Member] { return IsPreviewing(Member) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this, Member](ECheckBoxState State) { SetPreview(Member, State == ECheckBoxState::Checked); })
					[
						SNew(STextBlock)
						.Margin(FMargin(6.0f, 1.0f))
						.Text(LOCTEXT("Preview", "Preview"))
					]
				]
			];
	}

	void SDreamTuningPanel::ShowCard(FName Member)
	{
		const TSharedRef<FCardView>* Found = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& Card) { return Card->Card->Member == Member; });
		if (!Found)
		{
			return;
		}
		Model->SetCollapsed(*(*Found)->Card, false);
		ShowCategory((*Found)->Card->Category);
		if ((*Found)->Widget)
		{
			Contents->ScrollDescendantIntoView((*Found)->Widget, true, EDescendantScrollDestination::TopOrLeft);
		}
	}

	void SDreamTuningPanel::ShowCards(bool bNewTarget)
	{
		using namespace PanelImpl;
		UDreamSkyStyle* Style = Target.Style.Get();
		ShownLook = Model->GetShownCloudLook();
		const bool bFlat = Filter.IsActive();
		if (bFlat)
		{
			CategoryList->ClearSelection();
		}
		else
		{
			CategoryList->SetSelection(Categories[int32(Category)], ESelectInfo::Direct);
		}
		Contents->ClearChildren();
		auto AddText = [this](const FText& Text, bool bQuiet)
		{
			Contents->AddSlot().Padding(4.0f, 4.0f, 12.0f, 6.0f)
			[
				SNew(STextBlock).AutoWrapText(true).Text(Text).ColorAndOpacity(bQuiet ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground())
			];
		};
		if (Style && bFlat)
		{
			TArray<FText> Connected;
			for (const TSharedPtr<ECategory>& Item : Categories)
			{
				if (IsConnected(*Item))
				{
					Connected.Add(CategoryName(*Item));
				}
			}
			AddText(FText::Format(LOCTEXT("Searched", "Filtered settings. Only connected categories are included: {0}."), FText::Join(LOCTEXT("Comma", ", "), Connected)), true);
		}

		bool bAny = false;
		for (const TSharedRef<FCardView>& Card : Cards)
		{
			const bool bHere = Style && (bFlat || Card->Card->Category == Category);
			bool bRelaid = bFlat != Card->bFlat;
			for (int32 Index = 0; Index < Card->Parts.Num(); ++Index)
			{
				const TArray<FName> Shown = bHere ? Model->GetShown(*Card->Card, Filter, Index) : TArray<FName>();
				bRelaid |= Shown != Card->Parts[Index].Shown;
				Card->Parts[Index].Shown = Shown;
			}
			Card->bFlat = bFlat;
			if (!Card->IsShown())
			{
				for (FPartView& Part : Card->Parts)
				{
					for (const TSharedPtr<IDetailsView>& View : { Part.View, Part.AdvancedView })
					{
						if (View)
						{
							View->SetObject(nullptr);
						}
					}
				}
				continue;
			}
			bAny = true;
			if (!Card->Widget)
			{
				Card->Widget = MakeCard(Card);
			}
			for (int32 Index = 0; Index < Card->Parts.Num(); ++Index)
			{
				FPartView& Part = Card->Parts[Index];
				UObject* Owner = Part.Shown.IsEmpty() ? nullptr : Model->GetOwner(Card->Card->Parts[Index]);
				for (const bool bAdvanced : { false, true })
				{
					const TSharedPtr<IDetailsView>& View = bAdvanced ? Part.AdvancedView : Part.View;
					if (!View)
					{
						continue;
					}
					// (A half with nothing in it has nothing to lay out.)
					UObject* Shown = Owner && !Card->RowsOf(Index, bAdvanced).IsEmpty() ? Owner : nullptr;
					const TArray<TWeakObjectPtr<UObject>>& Selected = View->GetSelectedObjects();
					if (!Shown)
					{
						if (!Selected.IsEmpty())
						{
							View->SetObject(nullptr);
						}
					}
					else if (bNewTarget || Selected.Num() != 1 || Selected[0].Get() != Shown)
					{
						// (Afresh even on the same object: a colour picker left open can then change nothing that has been locked.)
						View->SetObject(Shown, true);
					}
					else if (bRelaid)
					{
						View->ForceRefresh();
					}
				}
			}
			Contents->AddSlot().Padding(0.0f, 0.0f, 10.0f, 8.0f)
			[
				Card->Widget.ToSharedRef()
			];
		}

		if (Style && !bFlat && Category == ECategory::Directing)
		{
			if (!DirectingPage)
			{
				DirectingPage = MakeDirectingPage();
			}
			const TArray<TWeakObjectPtr<UObject>>& Selected = DirectingView->GetSelectedObjects();
			if (bNewTarget || Selected.Num() != 1 || Selected[0].Get() != Style)
			{
				DirectingView->SetObject(Style, true);
			}
			Contents->AddSlot().Padding(0.0f, 0.0f, 10.0f, 8.0f)
			[
				DirectingPage.ToSharedRef()
			];
		}
		else if (DirectingView && !DirectingView->GetSelectedObjects().IsEmpty())
		{
			DirectingView->SetObject(nullptr);
		}

		bMomentsShown = Style && !bFlat && Category == ECategory::Moments;
		if (bMomentsShown)
		{
			if (!MomentsPage)
			{
				MomentsPage = MakeMomentsPage();
			}
			RefreshMomentRows();
			Contents->AddSlot().Padding(0.0f, 0.0f, 10.0f, 8.0f)
			[
				MomentsPage.ToSharedRef()
			];
		}

		if (!Style)
		{
			AddText(LOCTEXT("NoSky", "There is no Dream Sky in this level."), false);
			AddText(LOCTEXT("NoSkyHelp", "Place a Dream Sky, or open a level with one, and its settings appear here."), true);
		}
		else if (bFlat && !bAny)
		{
			AddText(LOCTEXT("NoneFound", "No connected setting matches."), false);
		}
		else if (!bFlat && !IsConnected(Category))
		{
			AddText(FText::Format(LOCTEXT("NotConnected", "{0}: not connected yet"), CategoryName(Category)), false);
			AddText(LOCTEXT("NotConnectedHelp", "Its settings have not moved. Edit them as before: on the Dream actors, in their assets or in the project settings."), true);
		}
	}

	void SDreamTuningPanel::Refresh()
	{
		if (bMomentsShown)
		{
			RefreshMomentRows();
		}
		if (bTierChanged)
		{
			// (A directed card's fields open in the Custom tier and fold in the others.)
			bTierChanged = false;
			for (const TSharedRef<FCardView>& Card : Cards)
			{
				if (!Card->Card->IsDirected())
				{
					continue;
				}
				for (const FPartView& Part : Card->Parts)
				{
					for (const TSharedPtr<IDetailsView>& View : { Part.View, Part.AdvancedView })
					{
						if (View && !View->GetSelectedObjects().IsEmpty())
						{
							View->ForceRefresh();
						}
					}
				}
			}
		}
		const FTarget Now = Model->GetTarget();
		if (!(Now == Target))
		{
			Target = Now;
			ShowCards(true);
		}
		else if (Model->GetShownCloudLook() != ShownLook)
		{
			// (Another look from the sky's own details, an undo or the console: the look card shows that one's settings.)
			ShowCards(false);
		}
	}

	void SDreamTuningPanel::HandleUndone()
	{
		Target = Model->GetTarget();
		ShowCards(true);
	}

	void SDreamTuningPanel::HandleChanged(UObject* Object, FPropertyChangedEvent& Event)
	{
		// A switch, another editor of the same style, sky or settings: the rows keep whether they differ from their defaults
		// until told.
		if (!Object)
		{
			return;
		}
		if (Event.Property && Event.Property->GetOwnerStruct() == FDreamSkyDirecting::StaticStruct() && Event.Property->GetFName() == GET_MEMBER_NAME_CHECKED(FDreamSkyDirecting, Mode))
		{
			bTierChanged = true;
		}
		for (const TSharedRef<FCardView>& Card : Cards)
		{
			for (FPartView& Part : Card->Parts)
			{
				for (const TSharedPtr<IDetailsView>& View : { Part.View, Part.AdvancedView })
				{
					if (View && !Part.Shown.IsEmpty() && View->GetSelectedObjects().ContainsByPredicate([Object](const TWeakObjectPtr<UObject>& Selected) { return Selected.Get() == Object; }))
					{
						View->InvalidateCachedState();
					}
				}
			}
		}
	}

	void SDreamTuningPanel::ChooseSky(ADreamSky* Sky)
	{
		Model->ChooseSky(Sky);
		Refresh();
	}

	void SDreamTuningPanel::ShowCategory(ECategory InCategory)
	{
		Category = InCategory;
		SetFilter(FFilter());
	}

	void SDreamTuningPanel::SetFilter(const FFilter& InFilter)
	{
		Filter = InFilter;
		if (!SearchBox->GetText().ToString().Equals(Filter.Search))
		{
			SearchBox->SetText(FText::FromString(Filter.Search));
		}
		ShowCards(false);
		Contents->ScrollToStart();
	}

	bool SDreamTuningPanel::IsEditingEnabled() const
	{
		return Target.Lock == ELock::None && Target == Model->GetTarget();
	}

	bool SDreamTuningPanel::IsEditingEnabled(const FPart& Part) const
	{
		return FModel::CanEdit(Target, Part) && Target == Model->GetTarget();
	}

	TSharedPtr<IDetailsView> SDreamTuningPanel::FindView(FName Member, int32 Part) const
	{
		const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; });
		return Card && (*Card)->Parts.IsValidIndex(Part) && !(*Card)->Parts[Part].Shown.IsEmpty() ? (*Card)->Parts[Part].View : nullptr;
	}

	TSharedPtr<IDetailsView> SDreamTuningPanel::FindAdvancedView(FName Member, int32 Part) const
	{
		const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; });
		return Card && (*Card)->Parts.IsValidIndex(Part) && !(*Card)->RowsOf(Part, true).IsEmpty() ? (*Card)->Parts[Part].AdvancedView : nullptr;
	}

	TArray<FName> SDreamTuningPanel::GetShown(FName Member, int32 Part) const
	{
		const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; });
		return Card && (*Card)->Parts.IsValidIndex(Part) ? (*Card)->Parts[Part].Shown : TArray<FName>();
	}

	TArray<FName> SDreamTuningPanel::GetRows(FName Member, int32 Part, bool bAdvanced) const
	{
		const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; });
		return Card && (*Card)->Parts.IsValidIndex(Part) ? (*Card)->RowsOf(Part, bAdvanced) : TArray<FName>();
	}

	bool SDreamTuningPanel::HasAdvanced(FName Member) const
	{
		const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; });
		return Card && (*Card)->HasAdvanced();
	}

	bool SDreamTuningPanel::IsAdvancedOpen(FName Member) const
	{
		const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; });
		return Card && (*Card)->HasAdvanced() && (*Card)->bAdvancedOpen;
	}

	void SDreamTuningPanel::SetAdvancedOpen(FName Member, bool bOpen)
	{
		if (const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; }))
		{
			(*Card)->bAdvancedOpen = bOpen;
		}
	}

	bool SDreamTuningPanel::FCardView::IsAdvanced(int32 Part, FName Name) const
	{
		// (Not while a filter is on, which shows what it finds whole; the level's overrides keep their own.)
		const FPart& Each = Card->Parts[Part];
		return !bFlat && !Each.bOverrides && !Each.Common.Contains(Name);
	}

	TArray<FName> SDreamTuningPanel::FCardView::RowsOf(int32 Part, bool bAdvanced) const
	{
		TArray<FName> Rows;
		if (Parts.IsValidIndex(Part))
		{
			for (const FName& Name : Parts[Part].Shown)
			{
				if (IsAdvanced(Part, Name) == bAdvanced)
				{
					Rows.Add(Name);
				}
			}
		}
		return Rows;
	}

	bool SDreamTuningPanel::FCardView::HasAdvanced() const
	{
		for (int32 Part = 0; Part < Parts.Num(); ++Part)
		{
			if (!RowsOf(Part, true).IsEmpty())
			{
				return true;
			}
		}
		return false;
	}

	bool SDreamTuningPanel::IsCardOpen(FName Member) const
	{
		const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; });
		return Card && (*Card)->IsShown() && (Filter.IsActive() || !Model->IsCollapsed(*(*Card)->Card));
	}

	void SDreamTuningPanel::SetCardCollapsed(FName Member, bool bCollapsed)
	{
		if (const TSharedRef<FCardView>* Card = Cards.FindByPredicate([Member](const TSharedRef<FCardView>& C) { return C->Card->Member == Member; }))
		{
			Model->SetCollapsed(*(*Card)->Card, bCollapsed);
		}
	}

	void SDreamTuningPanel::AddRowButtons(const FOnGenerateGlobalRowExtensionArgs& Args, TArray<FPropertyRowExtensionButton>& OutButtons)
	{
		// (Every details view in the editor asks: only the cards' own rows get a star.)
		const TSharedPtr<IDetailTreeNode> Node = Args.OwnerTreeNode.Pin();
		const TSharedPtr<IDetailsView> View = Node ? Node->GetNodeDetailsViewSharedPtr() : nullptr;
		if (!View || !Args.PropertyHandle)
		{
			return;
		}
		const FPart* Part = nullptr;
		const FPartView* PartView = nullptr;
		for (const TSharedRef<FCardView>& Card : Cards)
		{
			for (int32 Index = 0; Index < Card->Parts.Num() && !Part; ++Index)
			{
				if (Card->Parts[Index].View == View || Card->Parts[Index].AdvancedView == View)
				{
					Part = &Card->Card->Parts[Index];
					PartView = &Card->Parts[Index];
				}
			}
		}
		if (!Part)
		{
			return;
		}
		const FString Path = Args.PropertyHandle->GeneratePathToProperty();
		const FName* Name = PartView->Shown.FindByPredicate([Part, &Path](const FName& Each) { return Part->PathOf(Each) == Path; });
		if (!Name)
		{
			return;
		}
		const FString Key = Part->KeyOf(*Name);
		const TWeakPtr<FModel> Weak = Model;
		auto IsStarred = [Weak, Key]
		{
			const TSharedPtr<FModel> Pinned = Weak.Pin();
			return Pinned && Pinned->IsFavourite(Key);
		};
		FPropertyRowExtensionButton& Star = OutButtons.AddDefaulted_GetRef();
		Star.Icon = TAttribute<FSlateIcon>::CreateLambda([IsStarred]
		{
			return FSlateIcon(FAppStyle::GetAppStyleSetName(), IsStarred() ? "DetailsView.PropertyIsFavorite" : "DetailsView.PropertyIsNotFavorite");
		});
		Star.Label = LOCTEXT("Star", "Favourite");
		Star.ToolTip = TAttribute<FText>::CreateLambda([IsStarred]
		{
			return IsStarred() ? LOCTEXT("Unstar", "Remove from favourites") : LOCTEXT("AddStar", "Add to favourites");
		});
		Star.UIAction = FUIAction(FExecuteAction::CreateLambda([Weak, Key]
		{
			if (const TSharedPtr<FModel> Pinned = Weak.Pin())
			{
				Pinned->SetFavourite(Key, !Pinned->IsFavourite(Key));
			}
		}));
	}

	void SDreamTuningPanel::CopyStyle()
	{
		// (What the copy is of is what the panel shows now: if that changes while the dialog is open, nothing is copied.)
		Refresh();
		const FTarget Of = Target;
		const FString Suggested = Model->SuggestCopyName();
		FSaveAssetDialogConfig Config;
		Config.DialogTitleOverride = LOCTEXT("CopyTitle", "Copy the Style for This Level");
		Config.DefaultPath = FPackageName::GetLongPackagePath(Suggested);
		Config.DefaultAssetName = FPackageName::GetShortName(Suggested);
		Config.AssetClassNames.Add(UDreamSkyStyle::StaticClass()->GetClassPathName());
		Config.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::Disallow;
		const FString Path = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().CreateModalSaveAssetDialog(Config);
		if (!Path.IsEmpty())
		{
			const FOutcome Outcome = Model->CopyStyle(Of, FPackageName::ObjectPathToPackageName(Path));
			Refresh();
			GEditor->RedrawLevelEditingViewports();
			EditorUI::Notify(Outcome.Message, Outcome.bOk, 12.0f);
		}
	}

	FText PanelTitle()
	{
		return LOCTEXT("PanelTitle", "Dream World Panel");
	}

	TSharedRef<SDockTab> SpawnPanelTab(const FSpawnTabArgs& Args)
	{
		const TSharedRef<SDreamTuningPanel> Panel = SNew(SDreamTuningPanel).Model(MakeShared<FModel>(GetMutableDefault<UDreamTuningSettings>()));
		PanelImpl::Opened = Panel;
		return SNew(SDockTab).TabRole(ETabRole::NomadTab)
			[
				Panel
			];
	}

	void OpenPanel(ADreamSky* Sky)
	{
		FGlobalTabmanager::Get()->TryInvokeTab(PanelTabName);
		if (const TSharedPtr<SDreamTuningPanel> Panel = PanelImpl::Opened.Pin(); Panel && Sky)
		{
			Panel->ChooseSky(Sky);
		}
	}
}

#undef LOCTEXT_NAMESPACE
