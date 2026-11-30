// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkyDetails.h"
#include "DreamSky.h"
#include "DreamTuningPanel.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Widgets/Input/SButton.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

void FDreamSkyDetails::Register()
{
	FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").RegisterCustomClassLayout(ADreamSky::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateLambda([]() -> TSharedRef<IDetailCustomization> { return MakeShared<FDreamSkyDetails>(); }));
}

void FDreamSkyDetails::Unregister()
{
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

#undef LOCTEXT_NAMESPACE
