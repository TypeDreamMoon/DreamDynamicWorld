// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyDetails.h"
#include "DreamSky.h"
#include "DreamSkyModifier.h"
#include "DreamSkySubsystem.h"
#include "DreamTuningPanel.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "IDetailGroup.h"
#include "Modules/ModuleManager.h"
#include "ObjectEditorUtils.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

void FDreamSkyDetails::Register()
{
	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyEditor.RegisterCustomClassLayout(ADreamSky::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateLambda([]() -> TSharedRef<IDetailCustomization> { return MakeShared<FDreamSkyDetails>(); }));
	FDreamSkyModifierDetails::Register();
}

void FDreamSkyDetails::Unregister()
{
	FDreamSkyModifierDetails::Unregister();
	if (FPropertyEditorModule* PropertyEditor = UObjectInitialized() ? FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor") : nullptr)
	{
		PropertyEditor->UnregisterCustomClassLayout(ADreamSky::StaticClass()->GetFName());
	}
}

void FDreamSkyDetails::CustomizeDetails(IDetailLayoutBuilder& Builder)
{
	TWeakObjectPtr<ADreamSky> Sky;
	for (const TWeakObjectPtr<ADreamSky>& Selected : Builder.GetObjectsOfTypeBeingCustomized<ADreamSky>())
	{
		Sky = Selected;
		break;
	}
	// Over the sky's own categories, which stay as they are.
	Builder.EditCategory("DreamWorldPanel", LOCTEXT("SkyCategory", "Dream World"), ECategoryPriority::Important)
		.AddCustomRow(DreamWorld::Tuning::PanelTitle())
		.WholeRowContent()
		.HAlign(HAlign_Left)
		[
			SNew(SButton)
			.Text(LOCTEXT("OpenPanel", "Open the Dream World Panel"))
			.ToolTipText(LOCTEXT("OpenPanelTip", "This sky's settings by category, an effect a card."))
			.OnClicked_Lambda([Sky]
			{
				DreamWorld::Tuning::OpenPanel(Sky.Get());
				return FReply::Handled();
			})
		];
}

void FDreamSkyModifierDetails::Register()
{
	FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").RegisterCustomClassLayout(UDreamSkyModifier::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateLambda([]() -> TSharedRef<IDetailCustomization> { return MakeShared<FDreamSkyModifierDetails>(); }));
}

void FDreamSkyModifierDetails::Unregister()
{
	if (FPropertyEditorModule* PropertyEditor = UObjectInitialized() ? FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor") : nullptr)
	{
		PropertyEditor->UnregisterCustomClassLayout(UDreamSkyModifier::StaticClass()->GetFName());
	}
}

namespace DreamSkyModifierDetails
{
	/** The timing's settings, in the order a moment goes through them. */
	static const FName Timing[] = {
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, FadeInSeconds),
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, HoldSeconds),
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, FadeOutSeconds),
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, Easing),
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, EasingExponent),
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, LookDissolveSeconds),
	};
	static const FName PostProcess[] = {
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, bUsePostProcess),
		GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, PostProcess),
	};
}

FDreamSkyModifierDetails::EGroup FDreamSkyModifierDetails::GroupOf(FName Property)
{
	using namespace DreamSkyModifierDetails;
	return MakeArrayView(Timing).Contains(Property) ? EGroup::Timing : MakeArrayView(PostProcess).Contains(Property) ? EGroup::PostProcess : EGroup::Action;
}

FText FDreamSkyModifierDetails::GroupName(FName Category)
{
	static const TMap<FName, FText> Names = {
		{ TEXT("Sun and Moon"), LOCTEXT("ModifierGroupSunMoon", "Sun and Moon") },
		{ TEXT("Ambient"), LOCTEXT("ModifierGroupAmbient", "Ambient Light") },
		{ TEXT("Fog"), LOCTEXT("ModifierGroupFog", "Fog") },
		{ TEXT("Sky"), LOCTEXT("ModifierGroupSky", "Sky") },
		{ TEXT("Clouds"), LOCTEXT("ModifierGroupClouds", "Clouds") },
		{ TEXT("Directing"), LOCTEXT("ModifierGroupDirecting", "Effect Tiers") },
		{ TEXT("Looks"), LOCTEXT("ModifierGroupLooks", "Looks") },
	};
	const FText* Name = Names.Find(Category);
	return Name ? *Name : FText::GetEmpty();
}

UDreamSkySubsystem* FDreamSkyModifierDetails::GetPreviewSky()
{
	UWorld* World = GEditor ? (GEditor->PlayWorld ? GEditor->PlayWorld.Get() : GEditor->GetEditorWorldContext().World()) : nullptr;
	return World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
}

bool FDreamSkyModifierDetails::TogglePreview(UDreamSkyModifier* Modifier)
{
	UDreamSkySubsystem* Sky = GetPreviewSky();
	if (!Sky || !Modifier)
	{
		return false;
	}
	if (IsInEffect(Modifier))
	{
		Sky->RemoveModifier(Modifier);
	}
	else
	{
		Sky->PlayMoment(Modifier, Modifier->HoldSeconds > 0.0f ? -1.0f : PreviewHoldSeconds);
	}
	if (GEditor)
	{
		GEditor->RedrawLevelEditingViewports();
	}
	return true;
}

bool FDreamSkyModifierDetails::IsInEffect(const UDreamSkyModifier* Modifier)
{
	const UDreamSkySubsystem* Sky = GetPreviewSky();
	return Sky && Modifier && Sky->GetModifiers().Contains(Modifier);
}

void FDreamSkyModifierDetails::CustomizeDetails(IDetailLayoutBuilder& Builder)
{
	TWeakObjectPtr<UDreamSkyModifier> Modifier;
	for (const TWeakObjectPtr<UDreamSkyModifier>& Selected : Builder.GetObjectsOfTypeBeingCustomized<UDreamSkyModifier>())
	{
		Modifier = Selected;
		break;
	}

	// The categories in the order they are made: its preview, then what it does, its timing and its post process.
	IDetailCategoryBuilder& Moment = Builder.EditCategory("DreamSkyMoment", LOCTEXT("ModifierMoment", "Moment"), ECategoryPriority::Important);
	IDetailCategoryBuilder& Action = Builder.EditCategory("DreamSkyAction", LOCTEXT("ModifierAction", "Action"));
	IDetailCategoryBuilder& Timing = Builder.EditCategory("DreamSkyTiming", LOCTEXT("ModifierTiming", "Timing"));
	IDetailCategoryBuilder& Post = Builder.EditCategory("DreamSkyPostProcess", LOCTEXT("ModifierPostProcess", "Post Process"));

	Moment.AddCustomRow(LOCTEXT("ModifierPreviewSearch", "Preview in the Editor"))
		.WholeRowContent()
		.HAlign(HAlign_Left)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton)
				.IsEnabled_Lambda([] { return GetPreviewSky() != nullptr; })
				.Text_Lambda([Modifier]
				{
					return IsInEffect(Modifier.Get()) ? LOCTEXT("ModifierPreviewStop", "Fade It Out") : LOCTEXT("ModifierPreview", "Preview in the Editor");
				})
				.ToolTipText(FText::Format(LOCTEXT("ModifierPreviewTip", "Plays it in the level open now (the game's while one is played): it fades in, holds for its Hold Seconds ({0} s where it holds until removed) and fades out. Nothing is saved with the level. While it is in effect, fades it out."),
					FText::AsNumber(PreviewHoldSeconds)))
				.OnClicked_Lambda([Modifier]
				{
					TogglePreview(Modifier.Get());
					return FReply::Handled();
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Font(IDetailLayoutBuilder::GetDetailFont())
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text_Lambda([Modifier]
				{
					const UDreamSkySubsystem* Sky = GetPreviewSky();
					if (!Sky)
					{
						return LOCTEXT("ModifierNoLevel", "No level to play it in.");
					}
					return IsInEffect(Modifier.Get())
						? FText::Format(LOCTEXT("ModifierInEffect", "In effect in the level: {0}"), FText::AsPercent(Sky->GetModifierAlpha(Modifier.Get())))
						: FText::GetEmpty();
				})
			]
		];

	// What it does: its settings, each kind (the category it is given) in a group of its own, under its priority.
	TMap<FName, IDetailGroup*> Groups;
	auto GroupFor = [&Groups, &Action](const FProperty& Property) -> IDetailGroup&
	{
		const FName Name = FObjectEditorUtils::GetCategoryFName(&Property);
		IDetailGroup*& Group = Groups.FindOrAdd(Name);
		if (!Group)
		{
			const FText Label = GroupName(Name);
			Group = &Action.AddGroup(Name, Label.IsEmpty() ? FObjectEditorUtils::GetCategoryText(&Property) : Label);
		}
		return *Group;
	};
	TArray<TSharedRef<IPropertyHandle>> InSunAndMoon;
	for (TFieldIterator<FProperty> It(UDreamSkyModifier::StaticClass()); It; ++It)
	{
		const FName Name = It->GetFName();
		const TSharedRef<IPropertyHandle> Handle = Builder.GetProperty(Name, UDreamSkyModifier::StaticClass());
		if (!It->HasAnyPropertyFlags(CPF_Edit) || !Handle->IsValidHandle())
		{
			continue;
		}
		if (Name == GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, Settings))
		{
			Builder.HideProperty(Handle);
			continue;
		}
		if (Name == GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, bPauseClock))
		{
			// (With where it holds the sun, which it goes with: placed below.)
			InSunAndMoon.Add(Handle);
			continue;
		}
		// (The timing's in its own order, below.)
		switch (GroupOf(Name))
		{
		case EGroup::Action: Action.AddProperty(Handle); break;
		case EGroup::Timing: break;
		case EGroup::PostProcess: Post.AddProperty(Handle); break;
		}
	}
	for (const FName Name : DreamSkyModifierDetails::Timing)
	{
		Timing.AddProperty(Builder.GetProperty(Name, UDreamSkyModifier::StaticClass()));
	}
	const TSharedRef<IPropertyHandle> Settings = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UDreamSkyModifier, Settings));
	uint32 Count = 0;
	Settings->GetNumChildren(Count);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		const TSharedPtr<IPropertyHandle> Child = Settings->GetChildHandle(Index);
		const FProperty* Property = Child ? Child->GetProperty() : nullptr;
		// (An override's switch is drawn on its row.)
		if (!Property || !Property->HasAnyPropertyFlags(CPF_Edit) || Property->HasMetaData(TEXT("InlineEditConditionToggle")))
		{
			continue;
		}
		IDetailGroup& Group = GroupFor(*Property);
		Group.AddPropertyRow(Child.ToSharedRef());
		if (Property->GetFName() == GET_MEMBER_NAME_CHECKED(FDreamSkyModifierSettings, SunPlace))
		{
			for (const TSharedRef<IPropertyHandle>& Handle : InSunAndMoon)
			{
				Group.AddPropertyRow(Handle);
			}
			InSunAndMoon.Reset();
		}
	}
	for (const TSharedRef<IPropertyHandle>& Handle : InSunAndMoon)
	{
		Action.AddProperty(Handle);
	}
}

#undef LOCTEXT_NAMESPACE
