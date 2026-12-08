// Copyright DreamMoon. All Rights Reserved.

#include "DDWInterfaceNames.h"
#include "DreamWorldParameters.h"
#include "Modules/ModuleManager.h"

class FDreamDynamicWorldInterfaceModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// The season and the ground at the view, for materials (spring, no water).
		FDreamWorldParameters::RegisterVector(DDW::Interface::ParameterOwner, DDW::Interface::SeasonParameter, FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	}

	virtual void ShutdownModule() override
	{
		FDreamWorldParameters::UnregisterOwner(DDW::Interface::ParameterOwner);
	}
};

IMPLEMENT_MODULE(FDreamDynamicWorldInterfaceModule, DreamDynamicWorldInterface)
