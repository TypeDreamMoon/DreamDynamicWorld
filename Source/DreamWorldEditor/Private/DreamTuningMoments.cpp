// Copyright DreamMoon. All Rights Reserved.

#include "DreamTuningMoments.h"

#include "DreamSkyMomentVolume.h"
#include "DreamSkySubsystem.h"
#include "DreamSkyTypes.h"

#include "Editor.h"
#include "EngineUtils.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

namespace DreamWorld::Tuning::Moments
{
	TArray<ADreamSkyMomentVolume*> VolumesOf(UWorld* World, const UDreamSkyModifier* Modifier)
	{
		TArray<ADreamSkyMomentVolume*> Volumes;
		if (World && Modifier)
		{
			for (TActorIterator<ADreamSkyMomentVolume> It(World); It; ++It)
			{
				if (It->Modifier == Modifier)
				{
					Volumes.Add(*It);
				}
			}
		}
		return Volumes;
	}

	int32 ShowVolumes(UWorld* World, const UDreamSkyModifier* Modifier)
	{
		TArray<AActor*> Actors;
		for (ADreamSkyMomentVolume* Volume : VolumesOf(World, Modifier))
		{
			// (While a game plays, the level's own, which the editor's selection and its viewports are of.)
			AActor* InEditor = World->IsPlayInEditor() ? EditorUtilities::GetEditorWorldCounterpartActor(Volume) : Volume;
			Actors.Add(InEditor ? InEditor : Volume);
		}
		if (!GEditor || Actors.IsEmpty())
		{
			return 0;
		}
		GEditor->SelectNone(false, true);
		for (AActor* Actor : Actors)
		{
			GEditor->SelectActor(Actor, true, false, true);
		}
		GEditor->NoteSelectionChange();
		GEditor->MoveViewportCamerasToActor(Actors, false);
		return Actors.Num();
	}

	FText DescribeDissolve(const UDreamSkySubsystem& Sky, EDreamSkyLayer Layer)
	{
		if (Layer >= EDreamSkyLayer::Num || Sky.GetLayerLookMix() >= 1.0f)
		{
			return FText::GetEmpty();
		}
		if (Sky.GetLayerLookFrom(Layer) == Sky.GetLayerLook(Layer))
		{
			return FText::GetEmpty();
		}
		// (The looks drawn, the sky's or the style's taken for As Style and Follow Sky; in the words of the card's own
		// choices, which are translated with the settings.)
		const TOptional<EDreamSkyCloudLook> From = Sky.ResolveLayerLookFrom(Layer);
		const TOptional<EDreamSkyCloudLook> To = Sky.ResolveLayerLook(Layer);
		if (From.IsSet() && To.IsSet() && From.GetValue() == To.GetValue())
		{
			return FText::GetEmpty();
		}
		auto Name = [](const TOptional<EDreamSkyCloudLook>& Look)
		{
			if (!Look.IsSet())
			{
				return LOCTEXT("LookDissolvingStyle", "the style's look");
			}
			const EDreamSkyCloudLook Cloud = Look.GetValue();
			return UEnum::GetDisplayValueAsText(Cloud == EDreamSkyCloudLook::Toon ? EDreamSkyLayerLook::Toon
				: Cloud == EDreamSkyCloudLook::Realistic ? EDreamSkyLayerLook::Realistic : EDreamSkyLayerLook::Painted);
		};
		return FText::Format(LOCTEXT("LookDissolving", "Dissolving from {0} to {1}, {2}"), Name(From), Name(To), FText::AsPercent(Sky.GetLayerLookMix()));
	}
}

#undef LOCTEXT_NAMESPACE
