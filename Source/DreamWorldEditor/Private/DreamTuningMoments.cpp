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

	FText DescribeLookLine(const FLookLine& Line)
	{
		// (In the words of the card's own choices, which are translated with the settings: the looks drawn, the sky's or
		// the style's taken for As Style and Follow Sky.)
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
		// (A dissolve shows whoever set it: a moment fading in, or one gone, the style's look coming back.)
		const FText Dissolve = Line.Mix < 1.0f && Line.From != Line.To
			? FText::Format(LOCTEXT("LookDissolving", "Dissolving from {0} to {1}, {2}"), Name(Line.From), Name(Line.To), FText::AsPercent(Line.Mix))
			: FText::GetEmpty();
		if (Line.Moment.IsNone())
		{
			return Dissolve;
		}
		const FText Now = FText::Format(LOCTEXT("LookFromMoment", "Now {0}, from the moment {1}"), UEnum::GetDisplayValueAsText(Line.Now), FText::FromName(Line.Moment));
		return Dissolve.IsEmpty() ? Now : FText::Format(LOCTEXT("LookFromMomentDissolving", "{0}. {1}"), Now, Dissolve);
	}

	FLookLine LookLineOf(const UDreamSkySubsystem& Sky, EDreamSkyLayer Layer)
	{
		FLookLine Line;
		if (Layer < EDreamSkyLayer::Num)
		{
			Line.Moment = Sky.GetLayerLookMoment(Layer);
			Line.Now = Sky.GetLayerLook(Layer);
			Line.From = Sky.ResolveLayerLookFrom(Layer);
			Line.To = Sky.ResolveLayerLook(Layer);
			Line.Mix = Sky.GetLayerLookMix();
		}
		return Line;
	}
}

#undef LOCTEXT_NAMESPACE
