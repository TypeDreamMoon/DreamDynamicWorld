// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

/** A Dream Sky's details: as they are, with a button over them that opens the Dream World Panel. */
class FDreamSkyDetails : public IDetailCustomization
{
public:
	static void Register();
	static void Unregister();

	virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override;
};
