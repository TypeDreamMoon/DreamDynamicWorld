// Copyright DreamMoon. All Rights Reserved.

#include "DreamSkySubsystem.h"
#include "DreamSkyAtmosphereBridge.h"
#include "DreamSky.h"
#include "DreamSkyCloudRenderer.h"
#include "DreamSkyEclipse.h"
#include "DreamSkyFunnels.h"
#include "DreamSkyLensFlare.h"
#include "DreamSkyLensGlare.h"
#include "DreamSkyModifier.h"
#include "DreamSkyMomentVolume.h"
#include "DreamSkyModule.h"
#include "DreamSkyStyle.h"
#include "DreamSkySunSplit.h"
#include "DreamWorldCelestial.h"
#include "DreamWorldSubsystem.h"

#include "Components/PostProcessComponent.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "JsonObjectConverter.h"
#include "Misc/App.h"
#include "SceneViewExtension.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamSkySubsystem)

static TAutoConsoleVariable<int32> CVarDreamSkyStarField(
	TEXT("DreamSky.StarField"), -1,
	TEXT("The dome's stars whatever the style says: 0 the stylized scatter, 1 the catalogue's; -1 = the style's StarField."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyLookDissolveSeconds(
	TEXT("DreamSky.LookDissolveSeconds"), -1.0f,
	TEXT("Every change of a layer's look, the style's too, dissolves over this many seconds; -1 = as the sky modifiers ask")
	TEXT(" (their LookDissolveSeconds)."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyLookDissolveHold(
	TEXT("DreamSky.LookDissolveHold"), -1.0f,
	TEXT("A dissolve under way between looks stays at this share of the pixels in the new look (0..1, to look at it or")
	TEXT(" measure it); -1 = it runs on."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarDreamSkySkyDetail(
	TEXT("DreamSky.SkyDetail"), 2,
	TEXT("How much of the night's and the high sky's detail the dome draws (the quality levels set it): 2 all of it; 1 no meteors,")
	TEXT(" satellites or noctilucent clouds; 0 none of those, nor the aurora or the ice halos."),
	ECVF_Scalability);

static TAutoConsoleVariable<float> CVarDreamSkySunPillar(
	TEXT("DreamSky.SunPillar"), -1.0f,
	TEXT("The sun pillar at this intensity whatever the style says (0 = none); -1 = the style's SunPillar."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkySunGlow(
	TEXT("DreamSky.SunGlow"), -1.0f,
	TEXT("The round glow beside the sun at this strength whatever the style says (0 = none; its height curve, radius and falloff the style's); -1 = the style's SunGlow."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarDreamSkyOpticsDays(
	TEXT("DreamSky.OpticsDays"), -1,
	TEXT("The rarer optics (halos, arcs, the sun pillar, iridescence, the glory) by the day: 1 = drawn for the day, 0 = each in full whenever the air allows it, -1 = the style's OpticsDays."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyIridescence(
	TEXT("DreamSky.Iridescence"), -1.0f,
	TEXT("Iridescent clouds at this intensity whatever the style says (0 = none); -1 = the style's Iridescence."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyHorizonRefraction(
	TEXT("DreamSky.HorizonRefraction"), -1.0f,
	TEXT("The sun's and the moon's disks lifted and squashed near the horizon this many times the air's own, whatever the style says (0 = round, where they are); -1 = the style's HorizonRefraction."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyGreenFlash(
	TEXT("DreamSky.GreenFlash"), -1.0f,
	TEXT("The green flash at this strength (0..1) whatever the style's switch, the horizon, the air and the clock say -- also on a stopped clock, while the sun's upper edge is")
	TEXT(" within a third of a degree over the horizon (0 = none); -1 = as the sky's bSeaHorizon and the style's GreenFlash say."),
	ECVF_Default);

namespace DreamSky::Subsystem
{
	/** Where a moon's directing holds it: nowhere (where the date has it) unless it is placed. */
	static FDreamMoonPin MoonPinOf(const FDreamSkyDirecting& Directed)
	{
		FDreamMoonPin Pin;
		if (Directed.Frame != EDreamSkyPlaceFrame::Physical)
		{
			Pin.Frame = Directed.Frame == EDreamSkyPlaceFrame::Compass ? FDreamMoonPin::EFrame::Compass : FDreamMoonPin::EFrame::FromSun;
			Pin.Azimuth = Directed.Azimuth;
			Pin.Elevation = Directed.Elevation;
		}
		return Pin;
	}

	/** The direction of the Milky Way's core (right ascension 266.4, declination -28.9 degrees) on a celestial sphere
	 *  set by its north pole and its March equinox (the catalogue stars' frame: x the equinox, z the pole). */
	static FVector GalacticCore(const FVector& Pole, const FVector& Equinox)
	{
		const FVector X = (Equinox - Pole * FVector::DotProduct(Equinox, Pole)).GetSafeNormal();
		const FVector Y = FVector::CrossProduct(X, Pole);
		const double Ra = FMath::DegreesToRadians(266.405);
		const double Dec = FMath::DegreesToRadians(-28.936);
		return (FMath::Cos(Dec) * (FMath::Cos(Ra) * X + FMath::Sin(Ra) * Y) + FMath::Sin(Dec) * Pole).GetSafeNormal();
	}

	/** A float console variable's value (-1, as those that force an effect read "the style's", when there is none). */
	static float ForcedFloat(const TCHAR* Name)
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		return Variable ? Variable->GetFloat() : -1.0f;
	}

	/** For a disk at a true elevation (degrees): how far to draw it higher and how tall, by the style's HorizonRefraction or DreamSky.HorizonRefraction. */
	static FVector2f DiskAir(const UDreamSkyStyle& Style, float Elevation)
	{
		FDreamSkyHorizonRefraction Air = Style.HorizonRefraction;
		const float Forced = CVarDreamSkyHorizonRefraction.GetValueOnGameThread();
		if (Forced >= 0.0f)
		{
			Air.bEnabled = true;
			Air.Lift = Forced;
			Air.Squash = Forced;
		}
		return Air.Evaluate(Elevation);
	}
}

static TAutoConsoleVariable<float> CVarDreamSkyMeteors(
	TEXT("DreamSky.Meteors"), -1.0f,
	TEXT("Scales the meteors' and satellites' rates whatever the style says (its Meteors.RateScale for the meteors, 1 for the")
	TEXT(" satellites; 100 = a dense sky to look at); -1 = the style's."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyStormCellStage(
	TEXT("DreamSky.StormCellStage"), -1.0f,
	TEXT("Holds every storm cell's cumulonimbus at this point of its life (0 none yet, 0.3 a tower near the top, 0.5 grown, 0.85 dying); -1 = the world clock's."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyShowerTowers(
	TEXT("DreamSky.ShowerTowers"), -1.0f,
	TEXT("How far a shower's cloud stands as towers of their own heights whatever the style says (0 = one heap, 1 = wholly); -1 = the style's CloudShowerTowers."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyTowerBillow(
	TEXT("DreamSky.TowerBillow"), -1.0f,
	TEXT("How far a storm's tower is heaped in turrets up its side whatever the style says (0 = its tiers as they were, 1 = wholly); -1 = the style's CloudTowerBillow."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyDeckRelief(
	TEXT("DreamSky.DeckRelief"), -1.0f,
	TEXT("How far a stratocumulus deck's top heaves in swells of two sizes whatever the style says (0 = one size of cell, 1 = wholly); -1 = the style's CloudDeckRelief."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyRainCurtains(
	TEXT("DreamSky.RainCurtains"), -1.0f,
	TEXT("How thick the rain hangs under raining clouds near the view whatever the style says (0 = none, 1 = a heavy shower's); -1 = the style's CloudRainCurtains."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyEveningCoherence(
	TEXT("DreamSky.EveningCoherence"), -1.0f,
	TEXT("How whole the evening's cumulus stand from base to top whatever the style says (0 = pieced together, 1 = whole); -1 = the style's CloudEveningCoherence."),
	ECVF_Default);

static TAutoConsoleVariable<float> CVarDreamSkyCloudClearing(
	TEXT("DreamSky.CloudClearing"), -1.0f,
	TEXT("Scales the clouds' clearing round the sun and the moon whatever the style says (0 = none, to compare); -1 = the style's."),
	ECVF_Default);

DECLARE_CYCLE_STAT(TEXT("DreamSky Update"), STAT_DreamSkyUpdate, STATGROUP_Game);

namespace DreamSky::Subsystem
{
	static const FName SnapshotKey(TEXT("DreamSky"));
	/** The clock's pause source while a modifier holding the sun asks for it to stand still. */
	static const FName SunPlacePause(TEXT("DreamSky.SunPlace"));
}

float FDreamSkyActiveModifier::GetAlpha() const
{
	if (!Modifier)
	{
		return 0.0f;
	}
	return bManual ? FMath::Clamp(Progress, 0.0f, 1.0f) * FMath::Clamp(Modifier->MaxAlpha, 0.0f, 1.0f) : Modifier->Shape(Progress);
}

int32 FDreamSkyActiveModifier::GetPriority() const
{
	return (Modifier ? Modifier->Priority : 0) + PriorityBoost;
}

static TAutoConsoleVariable<float> CVarDreamSkyLogLighting(
	TEXT("DreamSky.LogLighting"), 0.0f,
	TEXT("Log the lighting the sky applies (exposure, lights, fog, haze, indoors, the weather it came from) every this many seconds. 0 = off."),
	ECVF_Default);

UDreamSkySubsystem* UDreamSkySubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
}

UDreamSkyStyle* UDreamSkySubsystem::GetDefaultStyle()
{
	// The class defaults are the default style: its constructor writes the default curves.
	return GetMutableDefault<UDreamSkyStyle>();
}

bool UDreamSkySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor);
}

void UDreamSkySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	UDreamWorldSubsystem* Clock = Collection.InitializeDependency<UDreamWorldSubsystem>();
	if (Clock)
	{
		ClockSubsystem = Clock;
		TickHandle = Clock->OnWorldTick.AddUObject(this, &UDreamSkySubsystem::Update);
		CaptureHandle = Clock->OnCaptureSnapshot.AddWeakLambda(this, [this](FDreamWorldSnapshot& Snapshot) { CaptureSnapshot(Snapshot); });
		ApplyHandle = Clock->OnApplySnapshot.AddWeakLambda(this, [this](const FDreamWorldSnapshot& Snapshot) { ApplySnapshot(Snapshot); });
		RecaptureTask = Clock->GetScheduler().Register(TEXT("DreamSky.Recapture"), 0, 0.5, 0.0, [this] { return RecaptureIfChanged(); });
	}
	if (FApp::CanEverRender())
	{
		CloudViewExtension = FSceneViewExtensions::NewExtension<FDreamSkyCloudViewExtension>(GetWorld(), this);
	}
}

void UDreamSkySubsystem::Deinitialize()
{
	if (UDreamWorldSubsystem* Clock = ClockSubsystem.Get())
	{
		Clock->OnWorldTick.Remove(TickHandle);
		Clock->OnCaptureSnapshot.Remove(CaptureHandle);
		Clock->OnApplySnapshot.Remove(ApplyHandle);
		Clock->GetScheduler().Unregister(RecaptureTask);
		Clock->SetSunPin(FDreamSunPin());
		Clock->RemovePauseSource(DreamSky::Subsystem::SunPlacePause);
	}
	if (CloudViewExtension.IsValid())
	{
		CloudViewExtension->Detach();
		CloudViewExtension.Reset();
	}
	for (FDreamSkyActiveModifier& M : Modifiers)
	{
		if (M.PostProcess)
		{
			M.PostProcess->DestroyComponent();
		}
	}
	Modifiers.Reset();
	Skies.Reset();
	Super::Deinitialize();
}

void UDreamSkySubsystem::RegisterSky(ADreamSky* Sky)
{
	Skies.RemoveAll([](const TWeakObjectPtr<ADreamSky>& S) { return !S.IsValid(); });
	if (Sky && !Skies.Contains(Sky))
	{
		Skies.Add(Sky);
		if (Skies.Num() > 1)
		{
			UE_LOG(LogDreamSky, Warning, TEXT("%s: more than one Dream Sky in the level; %s is in charge."), *GetNameSafe(GetWorld()), *GetNameSafe(Skies[0].Get()));
		}
		bHasApplied = false;
	}
}

void UDreamSkySubsystem::UnregisterSky(ADreamSky* Sky)
{
	Skies.RemoveAll([Sky](const TWeakObjectPtr<ADreamSky>& S) { return !S.IsValid() || S.Get() == Sky; });
	bHasApplied = false;
}

ADreamSky* UDreamSkySubsystem::GetSky() const
{
	for (const TWeakObjectPtr<ADreamSky>& Sky : Skies)
	{
		if (ADreamSky* Alive = Sky.Get())
		{
			return Alive;
		}
	}
	return nullptr;
}

FDreamSkyLighting UDreamSkySubsystem::BlendLighting(const FDreamSkyLighting& From, const FDreamSkyLighting& To, float Alpha)
{
	FDreamSkyLighting Out = To;
	auto Mix = [Alpha](float A, float B) { return FMath::Lerp(A, B, Alpha); };
	auto MixC = [Alpha](const FLinearColor& A, const FLinearColor& B) { return FMath::Lerp(A, B, Alpha); };
	Out.SunColor = MixC(From.SunColor, To.SunColor);
	Out.SunIlluminance = Mix(From.SunIlluminance, To.SunIlluminance);
	Out.MoonColor = MixC(From.MoonColor, To.MoonColor);
	Out.MoonIlluminance = Mix(From.MoonIlluminance, To.MoonIlluminance);
	Out.MainLightColor = To.bMainLightIsMoon ? Out.MoonColor : Out.SunColor;
	Out.MainLightIlluminance = FMath::Max(Out.SunIlluminance, Out.MoonIlluminance);
	Out.SunOvercastScale = Mix(From.SunOvercastScale, To.SunOvercastScale);
	Out.MoonShadow = Mix(From.MoonShadow, To.MoonShadow);
	Out.AmbientSky = MixC(From.AmbientSky, To.AmbientSky);
	Out.AmbientEquator = MixC(From.AmbientEquator, To.AmbientEquator);
	Out.AmbientGround = MixC(From.AmbientGround, To.AmbientGround);
	Out.SkyLightIntensity = Mix(From.SkyLightIntensity, To.SkyLightIntensity);
	Out.FogColor = MixC(From.FogColor, To.FogColor);
	Out.FogDensity = Mix(From.FogDensity, To.FogDensity);
	Out.ExposureEV100 = Mix(From.ExposureEV100, To.ExposureEV100);
	return Out;
}

void UDreamSkySubsystem::Update(UDreamWorldSubsystem& Clock, float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DreamSkyUpdate);
	ADreamSky* Sky = GetSky();
	if (!Sky)
	{
		bHasApplied = false;
		Clock.SetMoonPin(FDreamMoonPin());
		Clock.SetSunPin(FDreamSunPin());
		Clock.RemovePauseSource(DreamSky::Subsystem::SunPlacePause);
		return;
	}
	const UDreamSkyStyle* Style = Sky->GetEffectiveStyle();
	if (!Style)
	{
		return;
	}

	// How each effect is directed; the moon where its directing holds it before the sun and moon are read.
	UpdateDirected(*Style, DeltaTime, Clock.IsCinematicMode());
	Clock.SetMoonPin(DreamSky::Subsystem::MoonPinOf(Directed[int32(EDreamSkyDirected::Moon)]));
	UpdateSunPin(Clock);
	UpdateSunSplit(Clock);
	const FDreamCelestialState& Celestial = Clock.GetCelestial();
	FDreamSkyLighting Target = Style->EvaluateLighting(Celestial);
	Look = Style->EvaluateLook(Celestial);
	Look.Aurora = Directed[int32(EDreamSkyDirected::Aurora)].Gate(Style->EvaluateAuroraPresence(Clock.GetCelestialSettings()));
	Look.Noctilucent = Directed[int32(EDreamSkyDirected::Noctilucent)].Gate(Style->EvaluateNoctilucentPresence(Clock.GetCelestialSettings(), Clock.GetDateTime()));
	// (Not with the moon held elsewhere: the date's eclipses go with the date's moon.)
	const bool bDateEclipses = Style->Eclipse.bFromSunAndMoon && Clock.GetCelestialSettings().Mode == EDreamCelestialMode::Realistic && !Clock.GetMoonPin().IsSet();
	if (bDateEclipses)
	{
		FVector2D Offset;
		// (As the picture has the sun: the disk the moon covers, the shadow opposite it.)
		Look.SolarEclipse = DreamSky::Eclipse::Solar(Celestial.SunDiskDirection, Celestial.MoonDirection, Offset);
		Look.SolarEclipseOffset = Offset;
		Look.LunarEclipse = DreamSky::Eclipse::Lunar(Celestial.SunDiskDirection, Celestial.MoonDirection, Offset);
		Look.LunarEclipseOffset = Offset;
	}
	// (While the sky cloud renderer draws the clouds their shadow falls on the ground through the sun's light function:
	// the overcast does not dim the sun light as well.)
	Style->ApplyWeather(Clock.GetEnvironment(), Target, Look, (Sky->DrawsClouds() || Sky->DrawsFlatClouds()) && Sky->SunLight);
	// The round glow beside the sun, by its height. The cover and an eclipse dim it through the halo's colour, which it
	// takes; the dust leaves that as it is, so it dims the glow here, as it does the sun's disk.
	{
		const FDreamWorldEnvironment& Env = Clock.GetEnvironment();
		const float Forced = CVarDreamSkySunGlow.GetValueOnGameThread();
		const float DustLeft = Env.bActive ? FMath::Max(1.0f - Style->DustSunDimming * FMath::Clamp(Env.Dust, 0.0f, 1.0f), 0.0f) : 1.0f;
		Look.SunGlow = FMath::Max(Forced >= 0.0f ? Forced : Style->SunGlow.Strength, 0.0f) * Style->SunGlow.AtElevation(Celestial.SunDiskElevation) * DustLeft;
	}
	// The physical sky (DreamAtmosphere) over the style's curves, as far as its grade says.
	// (The dome in a look of its own: the physical sky, or the style's gradient, on the dome as seen only. The sky light's
	// capture, the light and the fog keep the style's. The modifiers' and eclipses' changes to the style's colours reach
	// the dome's through how far its own are from them: DomeRatio.)
	// (Dissolving into a look of its own, its colours on that share of the pixels; out of one, its colours on the rest.
	// From one look of its own into another the new one's colours at once.)
	const TOptional<EDreamSkyCloudLook> DomeTo = FDreamSkyLayerLooks::Resolve(GetLayerLook(EDreamSkyLayer::Dome), Sky->GetSkyLook());
	const TOptional<EDreamSkyCloudLook> DomeFrom = FDreamSkyLayerLooks::Resolve(GetLayerLookFrom(EDreamSkyLayer::Dome), Sky->GetSkyLook());
	const TOptional<EDreamSkyCloudLook> DomeLook = DomeTo.IsSet() ? DomeTo : DomeFrom;
	const float DomeGradient = DomeLook.IsSet() ? (*DomeLook == EDreamSkyCloudLook::Realistic ? 0.0f : 1.0f) : -1.0f;
	DreamSky::AtmosphereBridge::FDomeOwn Dome;
	DreamSky::AtmosphereBridge::Apply(Clock, *Sky, *Style, Target, Look, DomeGradient, &Dome);
	bDomeOwn = Dome.bSet;
	DomeShare = Dome.Share;
	DomeOwnShare = !Dome.bSet ? 0.0f : DomeTo.IsSet() ? (DomeFrom.IsSet() ? 1.0f : LookMix) : 2.0f + LookMix;
	if (Dome.bSet)
	{
		auto Ratio = [](const FLinearColor& Own, const FLinearColor& Style)
		{
			auto One = [](float O, float S) { return S > 1.0e-8f ? FMath::Min(O / S, 1.0e3f) : 1.0f; };
			return FLinearColor(One(Own.R, Style.R), One(Own.G, Style.G), One(Own.B, Style.B), 1.0f);
		};
		DomeRatio[0] = Ratio(Dome.Zenith, Look.Zenith);
		DomeRatio[1] = Ratio(Dome.Horizon, Look.Horizon);
		DomeRatio[2] = Ratio(Dome.Ground, Look.Ground);
	}
	// Indoors goes in before the easing, so walking through a door fades the exposure rather than cutting it.
	Style->ApplyInterior(Clock.GetViewOcclusion(), Target);
	// The level's own scales over the style's lighting (everything below, lights and parameters alike, sees them).
	Sky->ApplyLightingOverrides(Target);

	// Ease while the clock runs; snap on jumps (scrubbing, set time, snapshots; every frame in cinematic updates) and while
	// it stands still.
	const bool bJumped = !bHasApplied || Clock.GetTimeJumpSerial() != LastJumpSerial;
	const bool bSnap = bJumped || !Clock.IsClockRunning() || Style->LightResponseTime <= 0.0f;
	LastJumpSerial = Clock.GetTimeJumpSerial();
	if (bSnap)
	{
		Eased = Target;
	}
	else
	{
		const float Alpha = 1.0f - FMath::Exp(-FMath::Max(DeltaTime, 0.0f) / Style->LightResponseTime);
		Eased = BlendLighting(Eased, Target, Alpha);
	}
	bHasApplied = true;

	// The sky modifiers over the eased lighting (they fade in and out themselves), the weather's and those the sky holds by
	// a condition among them; and the sky's conditional post processes. (Those follow their conditions with the clock
	// stopped as well: a door walked through still fades; a jump of the clock cuts them.)
	++UpdateSerial;
	TakeWeatherModifiers(Clock.GetEnvironment());
	TakeHeldModifiers(Clock);
	Sky->UpdateConditions(*this, Clock.GetTimeOfDay(), Clock.GetEnvironment(), Clock.GetViewOcclusion(), DeltaTime, bJumped);
	Applied = Eased;
	// (In cinematic updates every frame stands on its own: the fades are where they are heading.)
	ApplyModifiers(Applied, Look, DeltaTime, Clock.IsCinematicMode());
	ApplyEclipses(Applied, Look, *Style, Celestial, &Why[int32(EDreamSkyDirected::Eclipse)]);
	// (No eclipse now, and none to come from the date: not from the sun and the moon, not a Realistic clock, or the moon
	// held elsewhere. A modifier's comes all the same.)
	if (!bDateEclipses && Why[int32(EDreamSkyDirected::Eclipse)].Get(EDreamSkyWhy::EclipseNow) <= 0.0f)
	{
		Why[int32(EDreamSkyDirected::Eclipse)].Set(EDreamSkyWhy::Switch, 0.0f);
	}
	// (The moon's disk as large and as bright as its directing makes it, its glow with it -- by day as the style's
	// MoonByDay says, the dusk taking it over.)
	{
		const FDreamSkyDirecting& Moon = Directed[int32(EDreamSkyDirected::Moon)];
		float Size = FMath::Max(Moon.Size, 0.1f);
		float Bright = FMath::Max(Moon.Strength, 0.0f);
		FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Moon)];
		W.Begin();
		// (A preview shows it by day as directed.)
		const EDreamSkyMoonByDay ByDay = W.bPreview ? EDreamSkyMoonByDay::AsDirected : Style->MoonByDay;
		if (!Moon.IsPhysical() && ByDay != EDreamSkyMoonByDay::AsDirected)
		{
			const float Dusk = UDreamSkyStyle::MoonDusk(Celestial.SunElevation);
			if (ByDay == EDreamSkyMoonByDay::Hidden)
			{
				Bright *= Dusk;
				W.Set(EDreamSkyWhy::MoonByDay, Dusk);
			}
			else
			{
				Size = FMath::Lerp(1.0f, Size, Dusk);
				Bright = FMath::Lerp(1.0f, Bright, Dusk);
			}
		}
		// (Where the sun and the moon were read -- held where its directing holds it --, and how much of it is lit.)
		W.Set(EDreamSkyWhy::BelowHorizon, FMath::SmoothStep(-1.0f, 0.0f, Celestial.MoonElevation));
		W.Set(EDreamSkyWhy::Phase, 20.0f * Celestial.MoonIllumination);
		W.Set(EDreamSkyWhy::Switch, Bright > 0.0f || ByDay == EDreamSkyMoonByDay::Hidden ? 1.0f : 0.0f);
		W.Shown = W.Get(EDreamSkyWhy::BelowHorizon) * W.Get(EDreamSkyWhy::Phase) * W.Get(EDreamSkyWhy::MoonByDay) * W.Get(EDreamSkyWhy::Switch);
		Look.MoonDiskScale *= Size;
		Look.MoonDisk *= Bright;
		Look.MoonHalo *= Bright;
	}
	UpdateScreen(Clock, *Style, DeltaTime, bJumped || Clock.IsCinematicMode());
	UpdateLensSunReach(Clock, *Style, DeltaTime, bJumped || Clock.IsCinematicMode());
	UpdateLensFog(Clock, *Style, DeltaTime, bJumped || Clock.IsCinematicMode());
	UpdateModifierPostProcess(Sky);

	// A lightning flash goes on top, so it is as sudden as it should be.
	const FDreamSkyLighting Modified = Applied;
	Style->ApplyFlash(Clock.GetEnvironment(), Applied);
	Sky->ApplyLighting(Applied, *Style, bSnap);
	Sky->UpdateDome(Clock.GetViewLocation(), Clock.HasViewLocation());
	Sky->UpdateCloudShadow(Clock.GetViewLocation());
	bStylizedClouds = Sky->GetEffectiveCloudLook() != EDreamSkyCloudLook::Realistic;
	SkyLook = Sky->GetSkyLook();
	WriteParameters(Clock, *Style, Sky->DrawsClouds(), Sky->DrawsFlatClouds());
	if (Painting)
	{
		DreamSky::AtmosphereBridge::BindPainting(*Sky, Painting);
	}
	LogLighting(Clock);
	Applied = Modified;
}

void UDreamSkySubsystem::UpdateScreen(const UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce)
{
	// The rain (not the snow) where the view is out under the open sky, more of it looking up into it than down.
	const FDreamWorldEnvironment& Env = Clock.GetEnvironment();
	const float Rain = Env.bActive ? FMath::Clamp(Env.Precipitation, 0.0f, 1.0f) * (1.0f - FMath::Clamp(Env.SnowRatio, 0.0f, 1.0f)) : 0.0f;
	const FDreamViewOcclusion& Occlusion = Clock.GetViewOcclusion();
	const float Open = Occlusion.bValid ? 1.0f - FMath::Clamp(FMath::Max(Occlusion.Overhead, Occlusion.Interior), 0.0f, 1.0f) : 1.0f;
	const float Facing = Clock.HasViewRotation() ? FMath::Clamp(0.55f + 0.75f * float(Clock.GetViewRotation().Vector().Z), 0.1f, 1.0f) : 0.6f;
	const float Wind = FMath::Clamp(Env.Wind, 0.0f, 1.0f);
	float Target = FMath::Clamp(Rain * Open * Facing * (1.0f + 0.5f * Wind), 0.0f, 1.0f);

	// The frost: the snow out under the open sky in the cold. Indoors or in the warm it melts (to drops on the lens);
	// out in the cold with the snow over it stays a long while.
	const FDreamSkyScreenFrost& F = Style.ScreenFrost;
	const float Cold = Env.bActive ? 1.0f - FMath::SmoothStep(F.FullBelow, FMath::Max(F.StartsBelow, F.FullBelow + 0.1f), Env.Temperature) : 0.0f;
	const float Snow = Env.bActive ? FMath::Clamp(Env.Precipitation, 0.0f, 1.0f) * FMath::Clamp(Env.SnowRatio, 0.0f, 1.0f) : 0.0f;
	const float FrostTarget = FMath::Clamp(Cold * Open * FMath::Min(2.0f * Snow, 1.0f) * (0.8f + 0.4f * Wind), 0.0f, 1.0f);
	const float Thaw = FMath::Max(1.0f - Open, 1.0f - Cold);

	// The hot air's shimmer follows the weather as it is (the temperature eases itself).
	const FDreamSkyHeatHaze& Hz = Style.HeatHaze;
	const float Hot = Env.bActive ? FMath::SmoothStep(Hz.StartsAbove, FMath::Max(Hz.FullAbove, Hz.StartsAbove + 0.1f), Env.Temperature) : 0.0f;
	const float SunUp = FMath::SmoothStep(0.1f, 0.5f, float(Clock.GetCelestial().SunDirection.Z));
	const float Clear = 1.0f - FMath::SmoothStep(0.4f, 0.9f, Env.CloudCoverage);
	const float Dry = 1.0f - FMath::Clamp(Env.Precipitation, 0.0f, 1.0f);
	HeatHaze = Hot * SunUp * Clear * Dry * (1.0f - 0.5f * Wind);
	// (The road mirage: the hot ground under the sun, in dry clear air; the wind stirs the air over it but does not cool
	// the ground. The ground runs hotter than the air: its own, lower, temperatures.)
	const float HotGround = Env.bActive
		? FMath::SmoothStep(Hz.MirageStartsAbove, FMath::Max(Hz.MirageFullAbove, Hz.MirageStartsAbove + 0.1f), Env.Temperature) : 0.0f;
	Mirage = HotGround * SunUp * Clear * Dry;
	// (Directed: the heat gated; kept to the sun up in clear dry air, or not.)
	const FDreamSkyDirecting& HazeDirected = Directed[int32(EDreamSkyDirected::HeatHaze)];
	if (!HazeDirected.IsPhysical())
	{
		const float Seen = HazeDirected.bKeepSeeable ? SunUp * Clear * Dry : 1.0f;
		HeatHaze = HazeDirected.Gate(Hot) * Seen * (1.0f - 0.5f * Wind);
		Mirage = HazeDirected.Gate(HotGround) * Seen;
	}
	{
		// (What held them back, as reckoned here; the switches and the console's as the cloud renderer reads them. The
		// console's shimmer is a strength still gated by the heat; its mirage is as told, whatever the weather.)
		FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::HeatHaze)];
		W.Begin();
		const bool bPhysical = HazeDirected.IsPhysical();
		const bool bSeen = bPhysical || HazeDirected.bKeepSeeable;
		W.Set(EDreamSkyWhy::AirHeat, bPhysical ? Hot : HazeDirected.Gate(Hot));
		W.Set(EDreamSkyWhy::GroundHeat, bPhysical ? HotGround : HazeDirected.Gate(HotGround));
		W.Set(EDreamSkyWhy::SunHigh, bSeen ? SunUp : 1.0f);
		W.Set(EDreamSkyWhy::ClearDry, bSeen ? Clear * Dry : 1.0f);
		const float ForcedHaze = DreamSky::Subsystem::ForcedFloat(TEXT("DreamSky.HeatHaze"));
		const float ForcedMirage = DreamSky::Subsystem::ForcedFloat(TEXT("DreamSky.Mirage"));
		const bool bHazeOn = ForcedHaze >= 0.0f ? ForcedHaze > 0.0f : Hz.bEnabled && Hz.Intensity * HazeDirected.Strength > 0.0f;
		const bool bMirageOn = ForcedMirage >= 0.0f ? ForcedMirage > 0.0f : Hz.bEnabled && Hz.Mirage * HazeDirected.Strength > 0.0f;
		if (!bHazeOn && !bMirageOn)
		{
			W.Set(ForcedHaze >= 0.0f || ForcedMirage >= 0.0f ? EDreamSkyWhy::Forced : EDreamSkyWhy::Switch, 0.0f);
		}
		W.Shown = FMath::Max(bHazeOn ? HeatHaze : 0.0f, ForcedMirage >= 0.0f ? (bMirageOn ? 1.0f : 0.0f) : (bMirageOn ? Mirage : 0.0f));
	}

	// The rainbow: rain in the air, the light low and out of the clouds. (Below the horizon its top would be too.)
	const FDreamSkyRainbow& Rb = Style.Rainbow;
	const float Step = FMath::Max(DeltaTime, 0.0f);
	const float RainSeconds = Rain > RainInAir ? FMath::Max(Rb.AppearSeconds, 0.01f) : FMath::Max(Rb.LingerSeconds, 0.01f);
	RainInAir = bAtOnce ? Rain : FMath::Lerp(RainInAir, Rain, 1.0f - FMath::Exp(-Step / RainSeconds));
	// (The bow stands opposite the light as the picture has it.)
	const FVector BowLight = DreamSky::SunSplit::PictureLight(Applied, Clock.GetCelestial());
	const float LightZ = float(BowLight.Z);
	const float FadesAbove = FMath::Sin(FMath::DegreesToRadians(FMath::Clamp(Rb.FadesAboveElevation, 0.0f, 89.0f)));
	const float GoneAbove = FMath::Max(FMath::Sin(FMath::DegreesToRadians(FMath::Clamp(Rb.GoneAboveElevation, 0.0f, 90.0f))), FadesAbove + 0.01f);
	// (How high the light stands goes by the centre the bow is drawn round: its directing may hold it up. Kept seeable,
	// the light has to be up.)
	const FDreamSkyDirecting& Bow = Directed[int32(EDreamSkyDirected::Rainbow)];
	const float CentreZ = float(FDreamSkyRainbow::Centre(-BowLight, Bow).Z);
	const float Low = (1.0f - FMath::SmoothStep(FadesAbove, GoneAbove, -CentreZ)) * (Bow.bKeepSeeable ? FMath::SmoothStep(-0.02f, 0.03f, LightZ) : 1.0f);
	const float CloudFull = FMath::Max(Rb.CloudCoverFull, Rb.CloudCoverFrom + 0.01f);
	const float LightOut = (1.0f - FMath::SmoothStep(Rb.CloudCoverFrom, CloudFull, Env.bActive ? Env.CloudCoverage : 0.0f)) * (Applied.bMainLightIsMoon ? 1.0f : Applied.SunOvercastScale);
	// (And the fog's: its drops are too small to part the colours -- a broad white fogbow; a drizzle's in between.)
	const float RainAir = FMath::Min(2.0f * RainInAir, 1.0f);
	const float FogAir = Env.bActive ? Rb.FogInAir(Env.Fog) : 0.0f;
	RainbowFineness = Rb.Fineness(FogAir, RainAir, Rain);
	// (The weather -- the clouds before the light, the rain or the fog in the air -- as far as the directing asks it.)
	RainbowLight = Low * FMath::Lerp(FMath::Min(LightOut * FMath::Max(Bow.Gain, 1.0f), 1.0f), 1.0f, FMath::Clamp(Bow.Waive, 0.0f, 1.0f));
	RainbowRainHere = Bow.Gate(FMath::Max(RainAir, FogAir));
	Rainbow = RainbowRainHere * RainbowLight;
	{
		// (What held it back, as reckoned here; its switch and the console's as the cloud renderer reads them.)
		FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Rainbow)];
		W.Begin();
		const float Forced = DreamSky::Subsystem::ForcedFloat(TEXT("DreamSky.Rainbow"));
		if (Forced >= 0.0f)
		{
			W.Set(EDreamSkyWhy::Forced, Forced > 0.0f ? 1.0f : 0.0f);
		}
		else
		{
			W.Set(EDreamSkyWhy::Switch, Rb.bEnabled && Rb.Intensity * Bow.Strength > 0.0f ? 1.0f : 0.0f);
		}
		W.Set(EDreamSkyWhy::LightHigh, 1.0f - FMath::SmoothStep(FadesAbove, GoneAbove, -CentreZ));
		W.Set(EDreamSkyWhy::Hours, Bow.bKeepSeeable ? FMath::SmoothStep(-0.02f, 0.03f, LightZ) : 1.0f);
		W.Set(EDreamSkyWhy::CloudsOnLight, FMath::Lerp(FMath::Min(LightOut * FMath::Max(Bow.Gain, 1.0f), 1.0f), 1.0f, FMath::Clamp(Bow.Waive, 0.0f, 1.0f)));
		W.Set(EDreamSkyWhy::Rain, RainbowRainHere);
		W.bRainOnMap = Rb.bFollowRain;
		W.Shown = Rainbow * W.Get(EDreamSkyWhy::Switch) * W.Get(EDreamSkyWhy::Forced);
	}

	// The glory: the light up, round the point away from it -- on the fog it lights, or on the clouds' tops with the view
	// over their base (the light on their tops is not behind them).
	const FDreamSkyGlory& Gl = Style.Glory;
	const float LightUp = FMath::SmoothStep(-0.02f, 0.03f, LightZ);
	const float GloryFogAir = Env.bActive ? FMath::SmoothStep(FMath::Min(Gl.FogFrom, Gl.FogFull - 0.01f), Gl.FogFull, Env.Fog) : 0.0f;
	const float ViewZ = Clock.HasViewLocation() ? float(Clock.GetViewLocation().Z) : -UE_BIG_NUMBER;
	const float OverBase = FMath::SmoothStep(Style.CloudLayerHeight - 20000.0f, Style.CloudLayerHeight, ViewZ);
	const float Cover = Env.bActive ? Env.CloudCoverage : Look.CloudCoverage;
	const float CloudsBelow = FMath::SmoothStep(FMath::Min(Gl.CloudCoverFrom, Gl.CloudCoverFull - 0.01f), Gl.CloudCoverFull, Cover);
	// (Directed: the fog, the clouds below and the cloud before the light as far as asked; the light up while it keeps
	// seeable. The view still has to be over the clouds' base to see it on them.)
	const FDreamSkyDirecting& GloryDirected = Directed[int32(EDreamSkyDirected::Glory)];
	if (GloryDirected.IsPhysical())
	{
		GloryInFog = GloryFogAir * LightUp * LightOut;
		GloryOnClouds = CloudsBelow * OverBase * LightUp;
	}
	else
	{
		const float Up = GloryDirected.bKeepSeeable ? LightUp : 1.0f;
		const float Out = FMath::Lerp(FMath::Min(LightOut * FMath::Max(GloryDirected.Gain, 1.0f), 1.0f), 1.0f, FMath::Clamp(GloryDirected.Waive, 0.0f, 1.0f));
		GloryInFog = GloryDirected.Gate(GloryFogAir) * Up * Out;
		GloryOnClouds = GloryDirected.Gate(CloudsBelow) * OverBase * Up;
	}
	{
		// (Two ways to it, on the fog or on the clouds below: theirs only while neither is open. Its switch, the console's
		// and the day's draw as the cloud renderer reads them.)
		FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Glory)];
		W.Begin();
		const bool bPhysical = GloryDirected.IsPhysical();
		const float Up = bPhysical || GloryDirected.bKeepSeeable ? LightUp : 1.0f;
		const float Fog = bPhysical ? GloryFogAir : GloryDirected.Gate(GloryFogAir);
		const float Out = bPhysical ? LightOut
			: FMath::Lerp(FMath::Min(LightOut * FMath::Max(GloryDirected.Gain, 1.0f), 1.0f), 1.0f, FMath::Clamp(GloryDirected.Waive, 0.0f, 1.0f));
		const float Below = (bPhysical ? CloudsBelow : GloryDirected.Gate(CloudsBelow)) * OverBase;
		W.Set(EDreamSkyWhy::Hours, Up);
		if (FMath::Max(Fog * Out, Below) < 0.05f)
		{
			W.Set(EDreamSkyWhy::Fog, Fog);
			W.Set(EDreamSkyWhy::CloudsOnLight, Fog >= 0.05f ? Out : 1.0f);
			W.Set(EDreamSkyWhy::CloudsBelow, Below);
		}
		const float Forced = DreamSky::Subsystem::ForcedFloat(TEXT("DreamSky.Glory"));
		if (Forced >= 0.0f)
		{
			W.Set(EDreamSkyWhy::Forced, Forced > 0.0f ? 1.0f : 0.0f);
		}
		else
		{
			W.Set(EDreamSkyWhy::Switch, Gl.bEnabled && Gl.Intensity * GloryDirected.Strength > 0.0f ? 1.0f : 0.0f);
		}
		W.Set(EDreamSkyWhy::Today, GloryDirected.Today(GetOpticsToday(FDreamSkyOpticsDays::EWhich::Glory)));
		W.Shown = FMath::Max(GloryInFog, GloryOnClouds) * W.Get(EDreamSkyWhy::Forced) * W.Get(EDreamSkyWhy::Switch) * W.Get(EDreamSkyWhy::Today);
	}

	// The green flash: the sun's disk as it is last seen (or first) -- its upper edge, as drawn (lifted and squashed by
	// the air), going under the horizon, or, in a style whose disk fades as it sets, its colour going -- whichever comes
	// first: a second or so before, or after it shows, whatever pace the clock keeps. (A jump of the clock or a cinematic
	// frame gives no pace: none then.)
	{
		const FDreamSkyGreenFlash& G = Style.GreenFlash;
		const float SunElevation = Clock.GetCelestial().SunDiskElevation;
		const FVector2f Air = DreamSky::Subsystem::DiskAir(Style, SunElevation);
		const float Edge = SunElevation + Air.X + Style.SunDiskSize * FMath::Max(Look.SunDiskScale, 0.05f) * Air.Y;
		const float Shown = Style.SunDiskColor.GetLinearColorValue(SunElevation).GetLuminance();
		const bool bPace = !bAtOnce && bHasSunEdge && Step > 0.0f;
		const float Rate = bPace ? (Edge - LastSunEdge) / Step : 0.0f;
		const float ShownRate = bPace ? (Shown - LastSunShown) / Step : 0.0f;
		LastSunEdge = Edge;
		LastSunShown = Shown;
		bHasSunEdge = true;
		const float Flash = Edge > 0.0f && Shown > 0.0f ? FMath::Max(G.Envelope(Edge, Rate), G.Envelope(Shown, ShownRate)) : 0.0f;
		const ADreamSky* SkyActor = GetSky();
		const float Clean = Env.bActive ? G.CleanAir(Env.Fog, Env.Dust, Look.Haze.A, Env.CloudCoverage) : G.CleanAir(0.0f, 0.0f, Look.Haze.A, Look.CloudCoverage);
		// (Directed: the clean air as far as asked; waived at all, any horizon.)
		const FDreamSkyDirecting& Gf = Directed[int32(EDreamSkyDirected::GreenFlash)];
		const bool bHorizon = SkyActor && (SkyActor->bSeaHorizon || Gf.Waive > 0.0f);
		GreenFlash = G.bEnabled && bHorizon ? Flash * Gf.Gate(Clean) : 0.0f;
		const float Forced = CVarDreamSkyGreenFlash.GetValueOnGameThread();
		if (Forced >= 0.0f)
		{
			GreenFlash = FMath::Clamp(Forced, 0.0f, 1.0f) * FMath::Max(Flash, Edge > 0.0f && Edge < 0.3f ? 1.0f : 0.0f);
		}
		FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::GreenFlash)];
		W.Begin();
		if (Forced >= 0.0f)
		{
			W.Set(EDreamSkyWhy::Forced, Forced > 0.0f ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::SunsetWindow, FMath::Max(Flash, Edge > 0.0f && Edge < 0.3f ? 1.0f : 0.0f));
		}
		else
		{
			W.Set(EDreamSkyWhy::Switch, G.bEnabled ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::SeaHorizon, bHorizon ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::CleanAir, Gf.Gate(Clean));
			W.Set(EDreamSkyWhy::SunsetWindow, Flash);
		}
		W.Shown = GreenFlash;
	}

	if (bAtOnce)
	{
		ScreenWetness = Target;
		ScreenFrost = FrostTarget;
		return;
	}
	const float FrostSeconds = FrostTarget > ScreenFrost ? F.FreezeSeconds : FMath::Lerp(F.LingerSeconds, F.MeltSeconds, Thaw);
	const float Frost = FMath::Lerp(ScreenFrost, FrostTarget, 1.0f - FMath::Exp(-Step / FMath::Max(FrostSeconds, 0.01f)));
	// (What melts is water on the lens a while.)
	Target = FMath::Max(Target, 0.6f * ScreenFrost * Thaw);
	ScreenFrost = Frost;

	const FDreamSkyScreenDroplets& S = Style.ScreenDroplets;
	const float Seconds = FMath::Max(Target > ScreenWetness ? S.WetSeconds : S.DrySeconds, 0.01f);
	ScreenWetness = FMath::Lerp(ScreenWetness, Target, 1.0f - FMath::Exp(-Step / Seconds));
}

void UDreamSkySubsystem::UpdateLensSunReach(const UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce)
{
	const FDreamSkyLensLeak& L = Style.LensLeak;
	// (Toward the disk as the view sees it: the air bends the sunlight that reaches the lens down from there.)
	const FVector Sun = DreamSky::LensFlare::SeenSunDirection(Clock).GetSafeNormal();
	UWorld* World = GetWorld();
	const bool bDrawn = DreamSky::LensFlare::LeakStrength(Style) > 0.0f || DreamSky::LensFlare::DirtStrength(Style) > 0.0f;
	if (!bDrawn || !World || !Clock.HasViewLocation() || L.ShadeDistance <= 0.0f)
	{
		LensSunReach = 1.0f;
		return;
	}
	float Target = 0.0f;
	if (Sun.Z > -0.05)
	{
		// Five traces from the lens toward the sun: its middle and four a little round it, so the lens passes into a
		// shadow over a soft edge (wider the further off what casts it) rather than at once. What the view looks out of
		// (the player's pawn) is not in the way.
		FCollisionQueryParams Query(SCENE_QUERY_STAT(DreamSkyLensSunReach), false);
		if (const APlayerController* Player = World->GetFirstPlayerController())
		{
			if (const APawn* Pawn = Player->GetPawn())
			{
				Query.AddIgnoredActor(Pawn);
			}
			if (const AActor* ViewTarget = Player->GetViewTarget())
			{
				Query.AddIgnoredActor(ViewTarget);
			}
		}
		const FVector Start = Clock.GetViewLocation();
		const double Length = double(L.ShadeDistance) * 100.0;
		FVector Side, Over;
		Sun.FindBestAxisVectors(Side, Over);
		const double Spread = FMath::Tan(FMath::DegreesToRadians(0.75));
		const FVector Offsets[5] = { FVector::ZeroVector, Side, -Side, Over, -Over };
		const float Weights[5] = { 0.4f, 0.15f, 0.15f, 0.15f, 0.15f };
		for (int32 Index = 0; Index < 5; ++Index)
		{
			const FVector Direction = (Sun + Offsets[Index] * Spread).GetSafeNormal();
			FHitResult Hit;
			if (!World->LineTraceSingleByChannel(Hit, Start, Start + Direction * Length, ECC_Visibility, Query))
			{
				Target += Weights[Index];
			}
		}
	}
	const float Seconds = FMath::Max(L.ShadeSeconds, 0.0f);
	LensSunReach = (bAtOnce || Seconds <= 0.0f) ? Target
		: FMath::Lerp(LensSunReach, Target, 1.0f - FMath::Exp(-FMath::Max(DeltaTime, 0.0f) / FMath::Max(Seconds, 0.001f)));
}

void UDreamSkySubsystem::UpdateLensFog(const UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce)
{
	const FDreamSkyLensFog& F = Style.LensFog;
	const FDreamWorldEnvironment& Env = Clock.GetEnvironment();
	const FDreamViewOcclusion& Occlusion = Clock.GetViewOcclusion();
	// (With no weather there is no air to tell: the lens is as warm as a room and clear.)
	const float Air = Env.bActive ? F.AirAtLens(Env.Temperature, Occlusion.bValid ? Occlusion.Interior : 0.0f) : F.IndoorTemperature;
	if (!Env.bActive || bAtOnce || !bLensTemperatureSet)
	{
		// (A cinematic frame or a jump of the clock: the lens has long taken the air's temperature.)
		LensTemperature = Air;
		LensFog = 0.0f;
		bLensTemperatureSet = Env.bActive;
		return;
	}
	const float Step = FMath::Max(DeltaTime, 0.0f);
	LensTemperature = FMath::Lerp(LensTemperature, Air, 1.0f - FMath::Exp(-Step / FMath::Max(F.WarmSeconds, 1.0f)));
	const float Target = F.MistFor(Air - LensTemperature);
	// (It forms over FormSeconds, and goes as the lens warms.)
	LensFog = Target > LensFog ? FMath::Lerp(LensFog, Target, 1.0f - FMath::Exp(-Step / FMath::Max(F.FormSeconds, 0.01f))) : Target;
}

float UDreamSkySubsystem::GetLightShaftStrength() const
{
	const ADreamSky* Sky = GetSky();
	const UDreamSkyStyle* Style = Sky ? Sky->GetEffectiveStyle() : nullptr;
	if (!Style || !bHasApplied)
	{
		return 0.0f;
	}
	const FDreamSkyLightShafts& S = Style->LightShafts;
	const float Broken = FMath::SmoothStep(FMath::Min(S.CoverStart, S.CoverFull - 0.01f), S.CoverFull, Look.CloudCoverage);
	const float Up = FMath::SmoothStep(0.0f, 0.05f, float(Applied.MainLightDirection.Z));
	return FMath::Max(Look.LightShafts, 0.0f) * Broken * Up;
}

void UDreamSkySubsystem::ApplyEclipses(FDreamSkyLighting& L, FDreamSkyLook& K, const UDreamSkyStyle& Style, const FDreamCelestialState& Celestial, FDreamSkyWhy* OutWhy) const
{
	using namespace DreamSky::Eclipse;
	// A coverage a modifier set (or turned) gets the moon, or the umbra, a place where it covers that much: along the
	// way it stood, or from the lower left.
	auto Place = [](float Coverage, FVector2D& Offset, float R)
	{
		if (Coverage <= 0.0f || FMath::Abs(DiskOverlap(float(Offset.Size()), R) - Coverage) <= 1.0e-3f)
		{
			return;
		}
		const FVector2D Way = Offset.Size() > 1.0e-3 && Offset.Size() < 100.0 ? Offset.GetSafeNormal() : FVector2D(-0.6, -0.8);
		Offset = Way * DistanceForOverlap(Coverage, R);
	};
	K.SolarEclipse = FMath::Clamp(K.SolarEclipse, 0.0f, 1.0f);
	K.LunarEclipse = FMath::Clamp(K.LunarEclipse, 0.0f, 1.0f);
	Place(K.SolarEclipse, K.SolarEclipseOffset, float(MoonToSun));
	Place(K.LunarEclipse, K.LunarEclipseOffset, float(UmbraRadius / MoonRadius));
	float Darkened = 0.0f;
	float Coppered = 0.0f;

	// The sun's light goes with its disk. The sky, its light and the exposure hold (the eye makes up for the failing light)
	// until DarkensFrom, then go toward a deep twilight -- the style's own with the sun TotalityTwilight under the
	// horizon --, the horizon all round glowing orange (the far air outside the moon's shadow), the brightest stars out.
	if (K.SolarEclipse > 0.0f)
	{
		const FDreamSkyEclipse& E = Style.Eclipse;
		const FDreamSkyDirecting& Ec = Directed[int32(EDreamSkyDirected::Eclipse)];
		L.SunIlluminance *= 1.0f - K.SolarEclipse;
		const float Physical = FMath::SmoothStep(FMath::Min(E.DarkensFrom, 0.99f), 1.0f, K.SolarEclipse);
		const float Dark = Ec.IsPhysical() ? Physical : Ec.Gate(Physical);
		Darkened = Dark;
		if (Dark > 0.0f)
		{
			FDreamCelestialState Dusk = Celestial;
			Dusk.SunElevation = Dusk.AirSunElevation = FMath::Clamp(E.TotalityTwilight, -18.0f, 0.0f);
			const FDreamSkyLighting DuskLight = Style.EvaluateLighting(Dusk);
			const FDreamSkyLook DuskLook = Style.EvaluateLook(Dusk);
			// (The exposure as an offset: the modifiers' and the level's changes to it stay.)
			L.ExposureEV100 += Dark * (DuskLight.ExposureEV100 - Style.EvaluateLighting(Celestial).ExposureEV100);
			L.SkyLightIntensity = FMath::Lerp(L.SkyLightIntensity, DuskLight.SkyLightIntensity, Dark);
			L.AmbientSky = FMath::Lerp(L.AmbientSky, DuskLight.AmbientSky, Dark);
			L.AmbientEquator = FMath::Lerp(L.AmbientEquator, DuskLight.AmbientEquator, Dark);
			L.AmbientGround = FMath::Lerp(L.AmbientGround, DuskLight.AmbientGround, Dark);
			const FLinearColor Ring(E.TotalityRing.R, E.TotalityRing.G, E.TotalityRing.B, 1.0f);
			L.FogColor = FMath::Lerp(L.FogColor, FLinearColor(Ring.R, Ring.G, Ring.B, L.FogColor.A) * Style.FogBrightness, Dark);
			K.Zenith = FMath::Lerp(K.Zenith, DuskLook.Zenith, Dark);
			K.Horizon = FMath::Lerp(K.Horizon, Ring, Dark);
			K.HorizonExponent = FMath::Lerp(K.HorizonExponent, FMath::Clamp(E.TotalityRingExponent, 0.05f, 1.0f), Dark);
			K.Ground = FMath::Lerp(K.Ground, DuskLook.Ground, Dark);
			K.CloudLit = FMath::Lerp(K.CloudLit, DuskLook.CloudLit, Dark);
			K.CloudShadow = FMath::Lerp(K.CloudShadow, DuskLook.CloudShadow, Dark);
			K.SunHalo *= 1.0f - Dark;
			if (Dark > K.StarIntensity)
			{
				K.StarIntensity = Dark;
				K.StarsHidden = 1.0f - FMath::Clamp(E.TotalityStars * Ec.Strength, 0.0f, 1.0f);
			}
		}
	}
	// The moon in the umbra: its light failing to a dark copper.
	if (K.LunarEclipse > 0.0f)
	{
		// (Directed: the copper from less of the moon in the umbra. The umbra drawn on the disk stays where it is.)
		const FDreamSkyDirecting& Ec = Directed[int32(EDreamSkyDirected::Eclipse)];
		const float Copper = Ec.IsPhysical() ? K.LunarEclipse : Ec.Gate(K.LunarEclipse);
		Coppered = Copper;
		L.MoonIlluminance *= FMath::Lerp(1.0f, FMath::Clamp(Style.Eclipse.BloodMoonLight, 0.0f, 1.0f), Copper);
		L.MoonColor = FMath::Lerp(L.MoonColor, L.MoonColor * Style.Eclipse.BloodMoonColor, Copper);
		K.MoonHalo *= FMath::Lerp(1.0f, 0.05f, Copper);
	}
	if (K.SolarEclipse > 0.0f || K.LunarEclipse > 0.0f)
	{
		L.MainLightColor = L.bMainLightIsMoon ? L.MoonColor : L.SunColor;
		L.MainLightIlluminance = L.bMainLightIsMoon ? L.MoonIlluminance : L.SunIlluminance;
	}
	// (What the directing let through, as reckoned here: how dark the sky went, how far the moon turned copper. The
	// date's eclipses and the switch for them are Update's.)
	if (OutWhy)
	{
		FDreamSkyWhy& W = *OutWhy;
		W.Begin();
		const bool bAny = K.SolarEclipse > 0.0f || K.LunarEclipse > 0.0f;
		W.Set(EDreamSkyWhy::EclipseNow, bAny ? 1.0f : 0.0f);
		if (bAny)
		{
			W.Set(EDreamSkyWhy::Covered, FMath::Max(Darkened, Coppered));
			if (K.SolarEclipse > K.LunarEclipse)
			{
				W.Set(EDreamSkyWhy::Totality, FMath::SmoothStep(0.96f, 1.0f, K.SolarEclipse));
			}
		}
		W.Shown = FMath::Max(Darkened, Coppered);
	}
}

FDreamSkyActiveModifier* UDreamSkySubsystem::FindModifier(const UDreamSkyModifier* Modifier, EDreamSkyModifierSource Source)
{
	return Modifiers.FindByPredicate([Modifier, Source](const FDreamSkyActiveModifier& M) { return M.Modifier == Modifier && M.Source == Source; });
}

FDreamSkyActiveModifier& UDreamSkySubsystem::FindOrAddModifier(UDreamSkyModifier* Modifier, EDreamSkyModifierSource Source)
{
	if (FDreamSkyActiveModifier* Found = FindModifier(Modifier, Source))
	{
		return *Found;
	}
	FDreamSkyActiveModifier& Added = Modifiers.AddDefaulted_GetRef();
	Added.Modifier = Modifier;
	Added.Source = Source;
	Added.Order = NextModifierOrder++;
	return Added;
}

void UDreamSkySubsystem::SetDrivenModifier(UDreamSkyModifier* Modifier, float Alpha, EDreamSkyModifierSource Source, int32 PriorityBoost)
{
	if (!Modifier || Source == EDreamSkyModifierSource::Script)
	{
		return;
	}
	FDreamSkyActiveModifier& M = FindOrAddModifier(Modifier, Source);
	// (Held twice in one update by one source: the larger.)
	const float Held = FMath::Clamp(Alpha, 0.0f, 1.0f);
	const bool bAgain = M.DrivenSerial == UpdateSerial;
	M.bManual = true;
	M.bRemoving = false;
	M.Progress = M.Target = bAgain ? FMath::Max(M.Target, Held) : Held;
	M.Rate = 0.0f;
	M.PriorityBoost = bAgain ? FMath::Max(M.PriorityBoost, PriorityBoost) : PriorityBoost;
	M.DrivenSerial = UpdateSerial;
}

void UDreamSkySubsystem::HoldModifier(const void* Holder, const void* Instance, UDreamSkyModifier* Modifier, float Alpha, EDreamSkyModifierSource Source, int32 PriorityBoost)
{
	if (!Modifier || Source == EDreamSkyModifierSource::Script)
	{
		ReleaseModifier(Holder, Instance);
		return;
	}
	FHeldModifier& Held = HeldModifiers.FindOrAdd(TPair<const void*, const void*>(Holder, Instance));
	Held.Modifier = Modifier;
	Held.Alpha = Alpha;
	Held.Source = Source;
	Held.PriorityBoost = PriorityBoost;
}

void UDreamSkySubsystem::ReleaseModifier(const void* Holder, const void* Instance)
{
	HeldModifiers.Remove(TPair<const void*, const void*>(Holder, Instance));
}

void UDreamSkySubsystem::RegisterMomentVolume(ADreamSkyMomentVolume* Volume)
{
	MomentVolumes.RemoveAll([](const TWeakObjectPtr<ADreamSkyMomentVolume>& V) { return !V.IsValid(); });
	if (Volume)
	{
		MomentVolumes.AddUnique(Volume);
	}
}

void UDreamSkySubsystem::UnregisterMomentVolume(ADreamSkyMomentVolume* Volume)
{
	MomentVolumes.RemoveAll([Volume](const TWeakObjectPtr<ADreamSkyMomentVolume>& V) { return !V.IsValid() || V.Get() == Volume; });
}

void UDreamSkySubsystem::TakeHeldModifiers(const UDreamWorldSubsystem& Clock)
{
	for (const TPair<TPair<const void*, const void*>, FHeldModifier>& Entry : HeldModifiers)
	{
		if (UDreamSkyModifier* Modifier = Entry.Value.Modifier.Get())
		{
			SetDrivenModifier(Modifier, Entry.Value.Alpha, Entry.Value.Source, Entry.Value.PriorityBoost);
		}
	}
	const bool bView = Clock.HasViewLocation();
	const FVector View = Clock.GetViewLocation();
	for (const TWeakObjectPtr<ADreamSkyMomentVolume>& Weak : MomentVolumes)
	{
		ADreamSkyMomentVolume* Volume = Weak.Get();
		if (!Volume || !Volume->Modifier)
		{
			continue;
		}
		const float Weight = bView ? Volume->WeightAt(View) : 0.0f;
		if (Volume->Trigger == EDreamSkyMomentTrigger::Follow)
		{
			const bool bIn = Weight > 0.0f;
			if (!Volume->bSpent && bIn)
			{
				SetDrivenModifier(Volume->Modifier, Weight, EDreamSkyModifierSource::Region);
			}
			// (Once: spent as the view first leaves.)
			Volume->bSpent |= Volume->bOnce && Volume->bWasIn && !bIn;
			Volume->bWasIn = bIn;
		}
		else
		{
			const bool bIn = Weight >= 1.0f;
			if (bIn && !Volume->bWasIn && !Volume->bSpent)
			{
				PlayMoment(Volume->Modifier);
				Volume->bSpent = Volume->bOnce;
			}
			Volume->bWasIn = bIn;
		}
	}
}

void UDreamSkySubsystem::TakeWeatherModifiers(const FDreamWorldEnvironment& Environment)
{
	for (const FDreamWorldWeightedObject& Entry : Environment.SkyModifiers)
	{
		if (UDreamSkyModifier* Modifier = Cast<UDreamSkyModifier>(Entry.Object.Get()))
		{
			SetDrivenModifier(Modifier, Entry.Weight, EDreamSkyModifierSource::Weather);
		}
	}
}

void UDreamSkySubsystem::AddModifier(UDreamSkyModifier* Modifier, float FadeInSeconds)
{
	if (!Modifier)
	{
		return;
	}
	FDreamSkyActiveModifier& M = FindOrAddModifier(Modifier);
	const float Seconds = FadeInSeconds >= 0.0f ? FadeInSeconds : Modifier->FadeInSeconds;
	if (M.bManual)
	{
		// (Its alpha as it stood, along the fade's linear progress: close enough to carry on from.)
		M.bManual = false;
	}
	M.Target = 1.0f;
	M.Rate = Seconds > 0.0f ? 1.0f / Seconds : 0.0f;
	M.bRemoving = false;
	// (A run of its own from here: held anew, told of anew.)
	M.HoldFor = FMath::Max(Modifier->HoldSeconds, 0.0f);
	M.Held = 0.0f;
	M.bToldIn = false;
	M.bToldOut = false;
}

void UDreamSkySubsystem::PlayMoment(UDreamSkyModifier* Modifier, float HoldSeconds, float FadeInSeconds)
{
	if (!Modifier)
	{
		return;
	}
	AddModifier(Modifier, FadeInSeconds);
	if (HoldSeconds >= 0.0f)
	{
		if (FDreamSkyActiveModifier* M = FindModifier(Modifier))
		{
			M->HoldFor = HoldSeconds;
		}
	}
}

void UDreamSkySubsystem::RemoveModifier(UDreamSkyModifier* Modifier, float FadeOutSeconds)
{
	FDreamSkyActiveModifier* M = FindModifier(Modifier);
	if (!M)
	{
		return;
	}
	const float Seconds = FadeOutSeconds >= 0.0f ? FadeOutSeconds : Modifier->FadeOutSeconds;
	M->Target = 0.0f;
	M->Rate = Seconds > 0.0f ? 1.0f / Seconds : 0.0f;
	M->bRemoving = true;
}

void UDreamSkySubsystem::SetModifierAlpha(UDreamSkyModifier* Modifier, float Alpha, float Seconds)
{
	if (!Modifier)
	{
		return;
	}
	FDreamSkyActiveModifier& M = FindOrAddModifier(Modifier);
	M.bManual = true;
	M.bRemoving = false;
	M.Target = FMath::Clamp(Alpha, 0.0f, 1.0f);
	M.Rate = Seconds > 0.0f ? FMath::Abs(M.Target - M.Progress) / Seconds : 0.0f;
}

void UDreamSkySubsystem::ClearModifiers(float FadeOutSeconds)
{
	for (FDreamSkyActiveModifier& M : Modifiers)
	{
		if (M.Source != EDreamSkyModifierSource::Script)
		{
			continue;
		}
		const float Seconds = FadeOutSeconds >= 0.0f ? FadeOutSeconds : (M.Modifier ? M.Modifier->FadeOutSeconds : 0.0f);
		M.Target = 0.0f;
		M.Rate = Seconds > 0.0f ? 1.0f / Seconds : 0.0f;
		M.bRemoving = true;
	}
}

float UDreamSkySubsystem::GetModifierAlpha(const UDreamSkyModifier* Modifier) const
{
	// (All its entries: a modifier the weather holds and a script added as well goes on twice.)
	float Alpha = 0.0f;
	for (const FDreamSkyActiveModifier& M : Modifiers)
	{
		Alpha = M.Modifier == Modifier ? FMath::Max(Alpha, M.GetAlpha()) : Alpha;
	}
	return Alpha;
}

TArray<UDreamSkyModifier*> UDreamSkySubsystem::GetModifiers() const
{
	TArray<const FDreamSkyActiveModifier*> Sorted;
	for (const FDreamSkyActiveModifier& M : Modifiers)
	{
		if (M.Modifier)
		{
			Sorted.Add(&M);
		}
	}
	Sorted.Sort([](const FDreamSkyActiveModifier& A, const FDreamSkyActiveModifier& B)
	{
		return A.GetPriority() != B.GetPriority() ? A.GetPriority() < B.GetPriority() : A.Order < B.Order;
	});
	TArray<UDreamSkyModifier*> Out;
	for (const FDreamSkyActiveModifier* M : Sorted)
	{
		Out.Add(M->Modifier);
	}
	return Out;
}

TArray<FDreamSkyModifierView> UDreamSkySubsystem::GetModifierStack() const
{
	TArray<const FDreamSkyActiveModifier*> Sorted;
	for (const FDreamSkyActiveModifier& M : Modifiers)
	{
		if (M.Modifier)
		{
			Sorted.Add(&M);
		}
	}
	Sorted.StableSort([](const FDreamSkyActiveModifier& A, const FDreamSkyActiveModifier& B)
	{
		return A.GetPriority() != B.GetPriority() ? A.GetPriority() < B.GetPriority() : A.Order < B.Order;
	});
	TArray<FDreamSkyModifierView> Out;
	for (const FDreamSkyActiveModifier* M : Sorted)
	{
		FDreamSkyModifierView& View = Out.AddDefaulted_GetRef();
		View.Modifier = M->Modifier;
		View.Source = M->Source;
		View.Priority = M->GetPriority();
		View.Alpha = M->GetAlpha();
		View.Fade = M->bManual || M->Source != EDreamSkyModifierSource::Script ? EDreamSkyModifierFade::Driven
			: M->bRemoving ? EDreamSkyModifierFade::FadingOut
			: M->Progress >= M->Target ? EDreamSkyModifierFade::In : EDreamSkyModifierFade::FadingIn;
		View.HoldFor = M->HoldFor;
		View.Held = M->Held;
	}
	return Out;
}

void UDreamSkySubsystem::UpdateLookDissolve(const EDreamSkyLayerLook* Was, const float* WasSeconds, float DeltaTime, bool bAtOnce)
{
	constexpr int32 Num = int32(EDreamSkyLayer::Num);
	// (The dissolve under way runs on; a layer changing look starts one over again, as long as the modifier giving it
	// the look or taking its own away asks -- the layers still dissolving then go straight to their new looks.)
	const float Forced = CVarDreamSkyLookDissolveSeconds.GetValueOnGameThread();
	const float Hold = CVarDreamSkyLookDissolveHold.GetValueOnGameThread();
	if (LookMix < 1.0f)
	{
		LookMix = !bAtOnce && LookDissolveSeconds > 0.0f ? FMath::Min(LookMix + FMath::Max(DeltaTime, 0.0f) / LookDissolveSeconds, 1.0f) : 1.0f;
		LookMix = Hold >= 0.0f && LookMix < 1.0f ? FMath::Min(Hold, 0.999f) : LookMix;
	}
	float Seconds = 0.0f;
	bool bChanged = false;
	for (int32 Index = 0; Index < Num && bLooksSet; ++Index)
	{
		if (LayerLooks[Index] != Was[Index])
		{
			bChanged = true;
			Seconds = FMath::Max(Seconds, Forced >= 0.0f ? Forced : FMath::Max(LayerLookSeconds[Index], WasSeconds[Index]));
		}
	}
	if (bChanged && Seconds > 0.0f && !bAtOnce)
	{
		for (int32 Index = 0; Index < Num; ++Index)
		{
			LayerLooksFrom[Index] = LayerLooks[Index] != Was[Index] ? Was[Index] : LayerLooks[Index];
		}
		LookMix = 0.0f;
		LookDissolveSeconds = Seconds;
	}
	else if (bChanged)
	{
		for (int32 Index = 0; Index < Num; ++Index)
		{
			LayerLooksFrom[Index] = LayerLooks[Index] != Was[Index] ? LayerLooks[Index] : LayerLooksFrom[Index];
		}
	}
	if (LookMix >= 1.0f || !bLooksSet)
	{
		FMemory::Memcpy(LayerLooksFrom, LayerLooks, sizeof(LayerLooksFrom));
		LookMix = 1.0f;
	}
	bLooksSet = true;
}

void UDreamSkySubsystem::UpdateDirected(const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce)
{
	EDreamSkyLayerLook Was[int32(EDreamSkyLayer::Num)];
	float WasSeconds[int32(EDreamSkyLayer::Num)];
	FMemory::Memcpy(Was, LayerLooks, sizeof(Was));
	FMemory::Memcpy(WasSeconds, LayerLookSeconds, sizeof(WasSeconds));
	for (int32 Index = 0; Index < int32(EDreamSkyDirected::Num); ++Index)
	{
		Directed[Index] = Style.Directed(EDreamSkyDirected(Index));
		FDreamSkyWhy& Record = Why[Index];
		Record.bModified = false;
		Record.Moment = NAME_None;
		Record.MomentAlpha = 0.0f;
		Record.bMomentShows = false;
		Record.bMomentTier = false;
		Record.MomentTier = Directed[Index].Mode;
	}
	for (int32 Index = 0; Index < int32(EDreamSkyLayer::Num); ++Index)
	{
		const EDreamSkyLayer Layer = EDreamSkyLayer(Index);
		LayerLooks[Index] = FDreamSkyLayerLooks::SupportsLook(Layer) ? Style.Looks.Get(Layer) : EDreamSkyLayerLook::AsStyle;
		LayerLookSeconds[Index] = 0.0f;
		LayerLookMoments[Index] = NAME_None;
	}
	// (The modifiers directing any, in the order they go on: ApplyModifiers.)
	TArray<const FDreamSkyActiveModifier*> Sorted;
	for (const FDreamSkyActiveModifier& M : Modifiers)
	{
		if (M.Modifier && (M.Modifier->Settings.Directing.Num() > 0 || M.Modifier->Settings.Looks.Num() > 0))
		{
			Sorted.Add(&M);
		}
	}
	Sorted.StableSort([](const FDreamSkyActiveModifier& A, const FDreamSkyActiveModifier& B)
	{
		return A.GetPriority() != B.GetPriority() ? A.GetPriority() < B.GetPriority() : A.Order < B.Order;
	});
	for (const FDreamSkyActiveModifier* M : Sorted)
	{
		const float Alpha = M->GetAlpha();
		for (const FDreamSkyDirectingOverride& Over : M->Modifier->Settings.Directing)
		{
			if (Over.Effect < EDreamSkyDirected::Num)
			{
				FDreamSkyDirecting& D = Directed[int32(Over.Effect)];
				const FDreamSkyDirecting Toward = Over.Directing.Resolve(Over.Effect);
				D = FDreamSkyDirecting::Blend(D, Toward, Alpha);
				FDreamSkyWhy& Record = Why[int32(Over.Effect)];
				Record.bModified |= Alpha > 0.0f;
				// (The one on top says: they go on in order.)
				if (Alpha > 0.0f)
				{
					Record.Moment = M->Modifier->GetFName();
					Record.MomentAlpha = Alpha;
					Record.bMomentShows = Toward.Waive > 0.0f && Toward.Presence > 0.0f;
					Record.bMomentTier = Toward.Mode != Style.Directed(Over.Effect).Mode;
					Record.MomentTier = Toward.Mode;
				}
			}
		}
		for (const FDreamSkyLayerLookOverride& Over : M->Modifier->Settings.Looks)
		{
			if (FDreamSkyLayerLooks::SupportsLook(Over.Layer) && Alpha >= 0.5f)
			{
				LayerLooks[int32(Over.Layer)] = Over.Look;
				LayerLookSeconds[int32(Over.Layer)] = FMath::Max(M->Modifier->LookDissolveSeconds, 0.0f);
				LayerLookMoments[int32(Over.Layer)] = M->Modifier->GetFName();
			}
		}
	}
	UpdateLookDissolve(Was, WasSeconds, DeltaTime, bAtOnce);
	// (A preview over them all: the conditions and the hours not asked, placed as the Artistic tier would where the world
	// would put it.)
	for (int32 Index = 0; Index < int32(EDreamSkyDirected::Num); ++Index)
	{
		Why[Index].bPreview = IsPreviewing(EDreamSkyDirected(Index));
		if (Why[Index].bPreview)
		{
			FDreamSkyDirecting& D = Directed[Index];
			if (D.Frame == EDreamSkyPlaceFrame::Physical)
			{
				const FDreamSkyDirecting Art = FDreamSkyDirecting::Preset(EDreamSkyDirected(Index), EDreamSkyEffectMode::Art);
				D.Frame = Art.Frame;
				D.Azimuth = Art.Azimuth;
				D.Elevation = Art.Elevation;
			}
			D.Waive = 1.0f;
			D.Presence = 1.0f;
			D.bKeepSeeable = false;
		}
	}
}

void UDreamSkySubsystem::UpdateSunPin(UDreamWorldSubsystem& Clock)
{
	TArray<const FDreamSkyActiveModifier*> Sorted;
	bool bPause = false;
	for (const FDreamSkyActiveModifier& M : Modifiers)
	{
		if (M.Modifier && M.Modifier->Settings.bOverride_SunPlace)
		{
			Sorted.Add(&M);
			bPause |= M.Modifier->bPauseClock;
		}
	}
	Sorted.StableSort([](const FDreamSkyActiveModifier& A, const FDreamSkyActiveModifier& B)
	{
		return A.GetPriority() != B.GetPriority() ? A.GetPriority() < B.GetPriority() : A.Order < B.Order;
	});
	const float NorthYaw = Clock.GetCelestialSettings().NorthYaw;
	// (Where the view looks, as a bearing from north; without a view, north.)
	const float ViewBearing = Clock.HasViewRotation() ? float(Clock.GetViewRotation().Yaw) - NorthYaw : 0.0f;
	FDreamSunPin Pin;
	for (const FDreamSkyActiveModifier* M : Sorted)
	{
		const float Alpha = M->GetAlpha();
		if (Alpha <= 0.0f)
		{
			continue;
		}
		const FDreamSkySunPlace& Place = M->Modifier->Settings.SunPlace;
		FDreamSunPin::FPlace& Out = Pin.Places.AddDefaulted_GetRef();
		Out.Azimuth = Place.Azimuth + (Place.Frame == EDreamSkySunFrame::FromView ? ViewBearing : 0.0f);
		Out.Elevation = Place.Elevation;
		Out.Weight = Alpha;
	}
	Clock.SetSunPin(Pin);
	if (bPause)
	{
		Clock.AddPauseSource(DreamSky::Subsystem::SunPlacePause);
	}
	else
	{
		Clock.RemovePauseSource(DreamSky::Subsystem::SunPlacePause);
	}
}

void UDreamSkySubsystem::SetPreview(EDreamSkyDirected Effect, bool bOn)
{
	if (Effect < EDreamSkyDirected::Num)
	{
		const uint32 Bit = 1u << uint32(Effect);
		Previews = bOn ? Previews | Bit : Previews & ~Bit;
	}
}

void UDreamSkySubsystem::ApplyModifiers(FDreamSkyLighting& Lighting, FDreamSkyLook& InOutLook, float DeltaTime, bool bAtOnce)
{
	const float Dt = FMath::Max(DeltaTime, 0.0f);
	// (Told once the stack has been gone through: a listener may add or remove modifiers.)
	TArray<TPair<TObjectPtr<UDreamSkyModifier>, EDreamSkyMomentPhase>> Told;
	for (int32 Index = Modifiers.Num() - 1; Index >= 0; --Index)
	{
		FDreamSkyActiveModifier& M = Modifiers[Index];
		if (!M.Modifier)
		{
			if (M.PostProcess)
			{
				M.PostProcess->DestroyComponent();
			}
			Modifiers.RemoveAt(Index);
			continue;
		}
		M.Progress = M.Rate > 0.0f && !bAtOnce ? FMath::FInterpConstantTo(M.Progress, M.Target, Dt, M.Rate) : M.Target;
		// A script's modifier: in full, held its while, then out by itself; told of at each step.
		if (M.Source == EDreamSkyModifierSource::Script && !M.bManual)
		{
			if (!M.bRemoving && M.Progress >= 1.0f)
			{
				if (!M.bToldIn)
				{
					M.bToldIn = true;
					Told.Emplace(M.Modifier, EDreamSkyMomentPhase::FadedIn);
				}
				M.Held += Dt;
				if (M.HoldFor > 0.0f && M.Held >= M.HoldFor)
				{
					const float Seconds = M.Modifier->FadeOutSeconds;
					M.Target = 0.0f;
					M.Rate = Seconds > 0.0f ? 1.0f / Seconds : 0.0f;
					M.bRemoving = true;
					M.Progress = M.Rate > 0.0f ? M.Progress : 0.0f;
				}
			}
			if (M.bRemoving && !M.bToldOut)
			{
				M.bToldOut = true;
				Told.Emplace(M.Modifier, EDreamSkyMomentPhase::FadingOut);
			}
		}
		const bool bLetGo = M.Source != EDreamSkyModifierSource::Script && M.DrivenSerial != UpdateSerial;
		if ((M.bRemoving && M.Progress <= 0.0f) || bLetGo)
		{
			if (M.Source == EDreamSkyModifierSource::Script && !M.bManual)
			{
				Told.Emplace(M.Modifier, EDreamSkyMomentPhase::Ended);
			}
			if (M.PostProcess)
			{
				M.PostProcess->DestroyComponent();
			}
			Modifiers.RemoveAt(Index);
		}
	}
	TArray<const FDreamSkyActiveModifier*> Sorted;
	for (const FDreamSkyActiveModifier& M : Modifiers)
	{
		Sorted.Add(&M);
	}
	Sorted.StableSort([](const FDreamSkyActiveModifier& A, const FDreamSkyActiveModifier& B)
	{
		return A.GetPriority() != B.GetPriority() ? A.GetPriority() < B.GetPriority() : A.Order < B.Order;
	});
	for (const FDreamSkyActiveModifier* M : Sorted)
	{
		M->Modifier->Settings.Apply(Lighting, InOutLook, M->GetAlpha());
	}
	for (const TPair<TObjectPtr<UDreamSkyModifier>, EDreamSkyMomentPhase>& Step : Told)
	{
		OnMoment.Broadcast(Step.Key, Step.Value);
	}
}

void UDreamSkySubsystem::UpdateModifierPostProcess(ADreamSky* Sky)
{
	// (Components of the sky actor: a sky that went away took them with it.)
	if (ModifierPostProcessSky.Get() != Sky)
	{
		for (FDreamSkyActiveModifier& M : Modifiers)
		{
			if (M.PostProcess && M.PostProcess->GetOwner() != Sky)
			{
				M.PostProcess->DestroyComponent();
				M.PostProcess = nullptr;
			}
		}
		ModifierPostProcessSky = Sky;
	}
	for (FDreamSkyActiveModifier& M : Modifiers)
	{
		const float Alpha = M.GetAlpha();
		const bool bWants = Sky && M.Modifier && M.Modifier->bUsePostProcess && Alpha > 0.0f;
		if (!bWants)
		{
			if (M.PostProcess)
			{
				M.PostProcess->DestroyComponent();
				M.PostProcess = nullptr;
			}
			continue;
		}
		if (!M.PostProcess)
		{
			M.PostProcess = NewObject<UPostProcessComponent>(Sky, NAME_None, RF_Transient);
			M.PostProcess->bUnbound = true;
			M.PostProcess->RegisterComponent();
		}
		M.PostProcess->Settings = M.Modifier->PostProcess;
		// (Over the sky's own exposure post process, which stands at -1.)
		M.PostProcess->Priority = float(M.Modifier->Priority);
		M.PostProcess->BlendWeight = Alpha;
	}
}

void UDreamSkySubsystem::CaptureSnapshot(FDreamWorldSnapshot& Snapshot) const
{
	FDreamSkySnapshotData Data;
	Data.NextOrder = int32(NextModifierOrder);
	for (const FDreamSkyActiveModifier& M : Modifiers)
	{
		// (The weather's and the conditions' come back with the next update.)
		if (!M.Modifier || M.Source != EDreamSkyModifierSource::Script)
		{
			continue;
		}
		FDreamSkyModifierState& State = Data.Modifiers.AddDefaulted_GetRef();
		State.Modifier = FSoftObjectPath(M.Modifier);
		State.Progress = M.Progress;
		State.Target = M.Target;
		State.Rate = M.Rate;
		State.bRemoving = M.bRemoving;
		State.bManual = M.bManual;
		State.Order = int32(M.Order);
		State.HoldFor = M.HoldFor;
		State.Held = M.Held;
		State.bToldIn = M.bToldIn;
		State.bToldOut = M.bToldOut;
	}
	FString Json;
	if (FJsonObjectConverter::UStructToJsonObjectString(Data, Json))
	{
		Snapshot.Extensions.Add(DreamSky::Subsystem::SnapshotKey, Json);
	}
}

void UDreamSkySubsystem::ApplySnapshot(const FDreamWorldSnapshot& Snapshot)
{
	for (FDreamSkyActiveModifier& M : Modifiers)
	{
		if (M.PostProcess)
		{
			M.PostProcess->DestroyComponent();
		}
	}
	Modifiers.Reset();
	NextModifierOrder = 0;
	const FString* Json = Snapshot.Extensions.Find(DreamSky::Subsystem::SnapshotKey);
	FDreamSkySnapshotData Data;
	if (!Json || !FJsonObjectConverter::JsonObjectStringToUStruct(*Json, &Data))
	{
		return;
	}
	NextModifierOrder = uint32(FMath::Max(Data.NextOrder, 0));
	for (const FDreamSkyModifierState& State : Data.Modifiers)
	{
		UObject* Found = State.Modifier.ResolveObject();
		UDreamSkyModifier* Modifier = Cast<UDreamSkyModifier>(Found ? Found : State.Modifier.TryLoad());
		if (!Modifier)
		{
			UE_LOG(LogDreamSky, Warning, TEXT("%s: a snapshot's sky modifier %s did not load; left out."), *GetNameSafe(GetWorld()), *State.Modifier.ToString());
			continue;
		}
		FDreamSkyActiveModifier& M = Modifiers.AddDefaulted_GetRef();
		M.Modifier = Modifier;
		M.Progress = State.Progress;
		M.Target = State.Target;
		M.Rate = State.Rate;
		M.bRemoving = State.bRemoving;
		M.bManual = State.bManual;
		M.Order = uint32(FMath::Max(State.Order, 0));
		M.HoldFor = FMath::Max(State.HoldFor, 0.0f);
		M.Held = FMath::Max(State.Held, 0.0f);
		M.bToldIn = State.bToldIn;
		M.bToldOut = State.bToldOut;
	}
}

void UDreamSkySubsystem::WriteParameters(UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, bool bRendererDrawsClouds, bool bFlatClouds)
{
	using namespace DreamSky::Names;
	auto With = [](const FLinearColor& C, float A) { return FLinearColor(C.R, C.G, C.B, A); };
	// (The layers' looks dissolving (DDW_LayerDissolve): how far, the flat clouds' tones, the aurora's and the stars'
	// as they were.)
	FVector4f DissolveFrom(1.0f, 0.0f, 1.0f, 0.0f);
	// How much of the night sky -- the stars, the Milky Way, the aurora, meteors and satellites, noctilucent clouds, the
	// moon to a dull disk -- the weather's haze, fog and cloud let through: one share for them all.
	{
		const FDreamWorldEnvironment& NightAir = Clock.GetEnvironment();
		NightSkyThroughShare = Style.NightSkyThrough(Look.Haze.A, NightAir.bActive ? NightAir.Fog : 0.0f, NightAir.bActive ? NightAir.CloudCoverage : 0.0f);
	}
	const float NightThrough = NightSkyThroughShare;
	const float MoonThrough = FMath::Lerp(FMath::Clamp(Style.MoonThroughHaze, 0.0f, 1.0f), 1.0f, NightThrough);

	// (The glow beside the sun has the two spare components -- its strength, its radius --, and the bridge writes its
	// falloff into the grade's: all three 0 while there is none, and the radius never 0 while there is one.)
	Clock.SetVectorParameter(MPC_Zenith, With(Look.Zenith, Look.SunGlow));
	Clock.SetVectorParameter(MPC_Horizon, With(Look.Horizon, Look.HorizonExponent));
	Clock.SetVectorParameter(MPC_Ground, With(Look.Ground, Look.SunGlow > 0.0f ? FMath::Clamp(Style.SunGlow.Radius, 2.0f, 90.0f) : 0.0f));
	// The dome as seen in a look of its own (its zenith's a 1, its horizon's a its share of the gradient); all 0 without.
	Clock.SetVectorParameter(MPC_DomeZenith, bDomeOwn ? With(Look.Zenith * DomeRatio[0], DomeOwnShare) : FLinearColor::Transparent);
	Clock.SetVectorParameter(MPC_DomeHorizon, bDomeOwn ? With(Look.Horizon * DomeRatio[1], DomeShare) : FLinearColor::Transparent);
	Clock.SetVectorParameter(MPC_DomeGround, bDomeOwn ? With(Look.Ground * DomeRatio[2], 0.0f) : FLinearColor::Transparent);
	// The layers' own looks the dome draws (0 as ever, 1 toon, 2 painted), and a painted dome's painting.
	{
		auto CodeOf = [](const TOptional<EDreamSkyCloudLook>& Own)
		{
			return !Own || *Own == EDreamSkyCloudLook::Realistic ? 0.0f : *Own == EDreamSkyCloudLook::Toon ? 1.0f : 2.0f;
		};
		auto Code = [this, &CodeOf](EDreamSkyLayer Layer) { return CodeOf(ResolveLayerLook(Layer)); };
		auto CodeFrom = [this, &CodeOf](EDreamSkyLayer Layer) { return CodeOf(ResolveLayerLookFrom(Layer)); };
		const bool bPainted = Code(EDreamSkyLayer::Dome) > 1.5f;
		const bool bPaintedFrom = CodeFrom(EDreamSkyLayer::Dome) > 1.5f;
		// The former optics channel stays zero on both sides of a dissolve, including for older materials.
		Clock.SetVectorParameter(MPC_LayerLooks, FLinearColor(Code(EDreamSkyLayer::SunMoon), bPainted ? 2.0f : 0.0f, 0.0f, Code(EDreamSkyLayer::Stars)));
		// (The looks the layers dissolve from, drawn over the share of the pixels the dissolve has not reached.)
		Clock.SetVectorParameter(MPC_LayerLooksFrom, FLinearColor(CodeFrom(EDreamSkyLayer::SunMoon), bPaintedFrom ? 2.0f : 0.0f,
			0.0f, CodeFrom(EDreamSkyLayer::Stars)));
		const FDreamSkyPaintedSky& P = Style.PaintedSky;
		Painting = (bPainted || bPaintedFrom) && P.IsSet() ? P.Panorama.LoadSynchronous() : nullptr;
		FVector4f Flow;
		FVector4f Painted = P.DomeParameters(Flow);
		Painted.X = Painting ? Painted.X : 0.0f;
		Clock.SetVectorParameter(MPC_PaintedSky, FLinearColor(Painted.X, Painted.Y, Painted.Z, Painted.W));
		Clock.SetVectorParameter(MPC_PaintedFlow, FLinearColor(Flow.X, Flow.Y, Flow.Z, Flow.W));
		Clock.SetVectorParameter(MPC_PaintedTint, P.Tint);
	}
	// (The disks as large as the look draws them -- larger near the horizon -- and their glows with them: a glow's
	// exponent, its tightness, over the scale squared.)
	const float SunScale = FMath::Max(Look.SunDiskScale, 0.05f);
	const float MoonScale = FMath::Max(Look.MoonDiskScale, 0.05f);
	Clock.SetVectorParameter(MPC_SunHalo, With(Look.SunHalo, FMath::Max(Style.SunHaloExponent / (SunScale * SunScale), 1.0f)));
	Clock.SetVectorParameter(MPC_SunDisk, With(Look.SunDisk, Style.SunDiskSize * SunScale));
	Clock.SetVectorParameter(MPC_MoonDisk, With(Look.MoonDisk * MoonThrough, Style.MoonDiskSize * MoonScale));
	Clock.SetVectorParameter(MPC_MoonHalo, With(Look.MoonHalo * MoonThrough, FMath::Max(Style.MoonHaloExponent / (MoonScale * MoonScale), 1.0f)));
	// (The air's refraction near the horizon: each disk drawn higher and squashed, by its true elevation.)
	{
		const FVector2f SunAir = DreamSky::Subsystem::DiskAir(Style, Clock.GetCelestial().SunDiskElevation);
		const FVector2f MoonAir = DreamSky::Subsystem::DiskAir(Style, Clock.GetCelestial().MoonElevation);
		Clock.SetVectorParameter(MPC_DiskRefraction, FLinearColor(SunAir.X, SunAir.Y, MoonAir.X, MoonAir.Y));
	}
	// The green flash on the sun's last (or first) sliver: its green and the disk's red-orange under it, both as bright as the
	// disk on the horizon and as far as the flash shows; how far down the showing part, how strongly.
	{
		const FDreamSkyGreenFlash& G = Style.GreenFlash;
		// (By the disk on the horizon -- by the time of the flash a style may have faded its disk away --, dimmer, its limb.)
		const FDreamSkyDirecting& Gf = Directed[int32(EDreamSkyDirected::GreenFlash)];
		const float Dim = FMath::Clamp(G.Brightness * Gf.Strength, 0.01f, 1.0f);
		const float Bright = Dim * Style.SunDiskColor.GetLinearColorValue(0.0f).GetLuminance() / FMath::Max(G.Tint.GetLuminance(), 1.0e-3f);
		const FLinearColor Tint = G.Tint * (GreenFlash * Bright);
		const FLinearColor Base = Style.SunDiskColor.GetLinearColorValue(0.0f) * (Dim * GreenFlash);
		Clock.SetVectorParameter(MPC_GreenFlash, FLinearColor(Tint.R, Tint.G, Tint.B, FMath::Clamp(G.Band * Gf.Size, 0.05f, 1.0f)));
		Clock.SetVectorParameter(MPC_GreenFlashBase, FLinearColor(Base.R, Base.G, Base.B, FMath::Clamp(G.Intensity, 0.0f, 1.0f)));
	}
	// The lightning's colour where it lights the sky and the clouds, as in the flash light and the ambient light.
	Clock.SetVectorParameter(MPC_FlashColor, FLinearColor(Style.LightningColor.R, Style.LightningColor.G, Style.LightningColor.B, 1.0f));
	Clock.SetVectorParameter(MPC_MoonLook, FLinearColor(FMath::Max(Style.MoonTerminatorSoftness, 0.002f), FMath::Max(Style.MoonEarthshine, 0.0f),
		FMath::Clamp(Style.MoonMaria, 0.0f, 1.0f), FMath::Clamp(Style.MoonFace, 0.0f, 1.0f)));
	Clock.SetVectorParameter(MPC_Stars, FLinearColor(Look.StarIntensity * NightThrough, Style.StarDensity, Style.StarTwinkle, FMath::Clamp(Look.StarsHidden, 0.0f, 1.0f)));
	Clock.SetVectorParameter(MPC_StarLook, FLinearColor(FMath::Max(Style.StarSize, 0.1f), FMath::Max(Style.StarTwinkleSpeed, 0.0f), FMath::Clamp(Style.StarDimmest, 0.0f, 1.0f), 0.0f));
	{
		const float SmallStar = FMath::Clamp(Style.StylizedStarSizeMin, 0.005f, 0.5f);
		Clock.SetVectorParameter(MPC_StarShape, FLinearColor(FMath::Max(Style.StylizedStarCells, 10.0f), SmallStar,
			FMath::Clamp(Style.StylizedStarSizeMax, SmallStar, 0.5f), FMath::Max(Style.CatalogueStarBrightest, 1.0f)));
	}
	// The afterglow band (from where the sun is under the horizon, as sines of its elevation: the dome compares the sun's
	// direction), and the high cloud's streaks.
	{
		const FDreamSkyGrade& G = Style.Grade;
		const float From = FMath::Clamp(G.AfterglowFrom, -30.0f, -0.1f);
		const float To = FMath::Clamp(G.AfterglowTo, From + 0.1f, 0.0f);
		Clock.SetVectorParameter(MPC_AfterglowLow, FLinearColor(G.AfterglowLowColor.R, G.AfterglowLowColor.G, G.AfterglowLowColor.B, FMath::Sin(FMath::DegreesToRadians(From))));
		Clock.SetVectorParameter(MPC_AfterglowHigh, FLinearColor(G.AfterglowHighColor.R, G.AfterglowHighColor.G, G.AfterglowHighColor.B, FMath::Sin(FMath::DegreesToRadians(To))));
		Clock.SetVectorParameter(MPC_SkyDetail, FLinearColor(FMath::Max(G.AfterglowHeight, 0.5f), FMath::Max(Style.CloudHighScale, 0.1f), FMath::Clamp(Style.CloudHighOpacity, 0.0f, 1.0f), 0.0f));
	}
	// The celestial sphere: its north pole as high as the latitude, toward north; the March equinox on the celestial
	// equator, as far west of the meridian (its hour angle) as the local sidereal time.
	FQuat StarTurn = FQuat::Identity;
	{
		using DreamWorld::Celestial::DirectionFromAngles;
		const FDreamCelestialSettings& Settings = Clock.GetCelestialSettings();
		const double Latitude = FMath::Clamp(Settings.Latitude, -89.9, 89.9);
		FVector Pole = DirectionFromAngles(Latitude, 0.0, Settings.NorthYaw);
		const FVector Meridian = DirectionFromAngles(90.0 - Latitude, 180.0, Settings.NorthYaw);
		const FVector East = DirectionFromAngles(0.0, 90.0, Settings.NorthYaw);
		const double Hour = FMath::DegreesToRadians(double(Clock.GetCelestial().StarRotation));
		FVector Equinox = FMath::Cos(Hour) * Meridian - FMath::Sin(Hour) * East;
		// (The Milky Way placed: the whole sphere turned the least way that brings its core where it is directed.)
		const FDreamSkyDirecting& Mw = Directed[int32(EDreamSkyDirected::MilkyWay)];
		if (Mw.Frame != EDreamSkyPlaceFrame::Physical)
		{
			const double Bearing = double(Mw.Azimuth) + (Mw.Frame == EDreamSkyPlaceFrame::FromLight ? double(DreamSky::SunSplit::PictureAzimuth(Clock.GetCelestial(), Clock.GetCelestialSettings().NorthYaw)) : 0.0);
			const FVector Toward = DirectionFromAngles(FMath::Clamp(double(Mw.Elevation), -90.0, 90.0), Bearing, Settings.NorthYaw);
			StarTurn = FQuat::FindBetweenNormals(DreamSky::Subsystem::GalacticCore(Pole, Equinox), Toward);
			Pole = StarTurn.RotateVector(Pole);
			Equinox = StarTurn.RotateVector(Equinox);
		}
		const int32 Forced = CVarDreamSkyStarField.GetValueOnGameThread();
		auto CatalogueOf = [&](const TOptional<EDreamSkyCloudLook>& StarsLook)
		{
			return Forced >= 0 ? Forced > 0 : StarsLook ? *StarsLook == EDreamSkyCloudLook::Realistic : Style.StarField == EDreamSkyStarField::Catalogue;
		};
		const bool bCatalogue = CatalogueOf(ResolveLayerLook(EDreamSkyLayer::Stars));
		DissolveFrom.W = CatalogueOf(ResolveLayerLookFrom(EDreamSkyLayer::Stars)) ? 1.0f : 0.0f;
		Clock.SetVectorParameter(MPC_StarPole, FLinearColor(float(Pole.X), float(Pole.Y), float(Pole.Z), bCatalogue ? 1.0f : 0.0f));
		Clock.SetVectorParameter(MPC_StarEquinox, FLinearColor(float(Equinox.X), float(Equinox.Y), float(Equinox.Z), FMath::Clamp(Style.StarContrast, 0.1f, 1.0f)));
	}
	// The Milky Way, as much as the night lets it show.
	{
		const FDreamSkyMilkyWay& MW = Style.MilkyWay;
		const FDreamCelestialState& Heavens = Clock.GetCelestial();
		const float Dark = FMath::SmoothStep(-MW.ShowsBelow, FMath::Max(-MW.FullBelow, -MW.ShowsBelow + 0.1f), -Applied.SunElevation);
		const float MoonLight = Heavens.MoonIllumination * FMath::SmoothStep(-2.0f, 10.0f, Heavens.MoonElevation);
		const float Moon = 1.0f - FMath::Clamp(MW.MoonWash, 0.0f, 1.0f) * FMath::Pow(FMath::Clamp(MoonLight, 0.0f, 1.0f), 0.6f);
		const float City = FMath::Exp(-1.0986f * FMath::Max(Look.LightPollution, 0.0f) / FMath::Max(MW.CityWash, 1.0e-3f));
		// (Directed: the wash as far as asked, the dark while it keeps seeable.)
		const FDreamSkyDirecting& Mw = Directed[int32(EDreamSkyDirected::MilkyWay)];
		MilkyWayVisibility = Mw.IsPhysical() ? Dark * Moon * City * NightThrough : (Mw.bKeepSeeable ? Dark : 1.0f) * Mw.Gate(Moon * City * NightThrough);
		const float Shows = FMath::Max(Look.MilkyWay, 0.0f) * FMath::Max(Look.StarIntensity, 0.0f) * MilkyWayVisibility * FMath::Max(Mw.Strength, 0.0f);
		{
			FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::MilkyWay)];
			W.Begin();
			// (Directed, the washes went through the gate together: theirs only where the gate held it back.)
			const bool bHeld = Mw.IsPhysical() || Mw.Gate(Moon * City * NightThrough) < 0.05f;
			W.Set(EDreamSkyWhy::Hours, Mw.IsPhysical() || Mw.bKeepSeeable ? Dark : 1.0f);
			W.Set(EDreamSkyWhy::Moonlight, bHeld ? Moon : 1.0f);
			W.Set(EDreamSkyWhy::CityLight, bHeld ? City : 1.0f);
			W.Set(EDreamSkyWhy::NightThrough, bHeld ? NightThrough : 1.0f);
			W.Set(EDreamSkyWhy::Switch, MW.bEnabled && MW.Intensity * Mw.Strength > 0.0f ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::SkyBright, MW.bEnabled ? 4.0f * Look.StarIntensity : 1.0f);
			W.Shown = MilkyWayVisibility * W.Get(EDreamSkyWhy::Switch) * W.Get(EDreamSkyWhy::SkyBright);
		}
		const FLinearColor Light = MW.Tint * Shows;
		Clock.SetVectorParameter(MPC_MilkyWay, FLinearColor(Light.R, Light.G, Light.B, FMath::Max(MW.Contrast, 0.25f)));
		Clock.SetVectorParameter(MPC_MilkyWayDust, FLinearColor(FMath::Max(MW.Dust, 0.0f), FMath::Max(MW.Saturation, 0.0f), 0.0f, 0.0f));
	}
	// The aurora toward the magnetic pole (north, or south below the equator in the realistic mode), as bright as the
	// night shows it.
	{
		const FDreamCelestialSettings& Settings = Clock.GetCelestialSettings();
		const FDreamSkyDirecting& Au = Directed[int32(EDreamSkyDirected::Aurora)];
		const bool bSouth = Settings.Mode == EDreamCelestialMode::Realistic && Settings.Latitude < 0.0;
		// (Placed: toward a bearing of its own, its lower edge as high as asked -- the arc as far off as that puts it.)
		double Bearing = bSouth ? 180.0 : 0.0;
		float ArcDistance = Style.Aurora.ArcDistance;
		if (Au.Frame != EDreamSkyPlaceFrame::Physical)
		{
			Bearing = double(Au.Azimuth) + (Au.Frame == EDreamSkyPlaceFrame::FromLight ? double(DreamSky::SunSplit::PictureAzimuth(Clock.GetCelestial(), Clock.GetCelestialSettings().NorthYaw)) : 0.0);
			if (Au.Elevation > 0.0f)
			{
				ArcDistance = Style.Aurora.LowerEdge / FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Au.Elevation, 1.0f, 89.0f)));
			}
		}
		const FVector Pole = DreamWorld::Celestial::DirectionFromAngles(0.0, Bearing, Settings.NorthYaw);
		// (The dark it needs, kept seeable; the haze and the cloud as far as its directing asks them.)
		const float Night = Au.bKeepSeeable ? UDreamSkyStyle::AuroraNight(Applied.SunElevation) : 1.0f;
		// (In tones: the aurora's own look's, else as the style asks and the clouds are not realistic.)
		auto TonesOf = [&](const TOptional<EDreamSkyCloudLook>& AuroraLook)
		{
			return AuroraLook ? *AuroraLook != EDreamSkyCloudLook::Realistic : Style.Aurora.bStylizedTones && bStylizedClouds;
		};
		const bool bAuroraTones = TonesOf(ResolveLayerLook(EDreamSkyLayer::Aurora));
		DissolveFrom.Z = TonesOf(ResolveLayerLookFrom(EDreamSkyLayer::Aurora)) ? -1.0f : 1.0f;
		const float Through = FMath::Lerp(FMath::Min(NightThrough * FMath::Max(Au.Gain, 1.0f), 1.0f), 1.0f, FMath::Clamp(Au.Waive, 0.0f, 1.0f));
		const float Strength = (CVarDreamSkySkyDetail.GetValueOnGameThread() >= 1 ? 1.0f : 0.0f)
			* FMath::Max(Look.Aurora, 0.0f) * Night * FMath::Max(Style.Aurora.Brightness * Au.Strength, 0.0f) * Through
			* (bAuroraTones ? -1.0f : 1.0f);
		{
			FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Aurora)];
			W.Begin();
			W.Set(EDreamSkyWhy::Quality, CVarDreamSkySkyDetail.GetValueOnGameThread() >= 1 ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::Presence, Look.Aurora);
			W.Set(EDreamSkyWhy::Hours, Night);
			W.Set(EDreamSkyWhy::NightThrough, Through);
			W.Set(EDreamSkyWhy::Switch, Style.Aurora.Brightness * Au.Strength > 0.0f ? 1.0f : 0.0f);
			W.Shown = W.Get(EDreamSkyWhy::Quality) * W.Get(EDreamSkyWhy::Presence) * Night * Through * W.Get(EDreamSkyWhy::Switch);
		}
		Clock.SetVectorParameter(MPC_Aurora, FLinearColor(Strength, Style.Aurora.Speed, float(Pole.X), float(Pole.Y)));
		Clock.SetVectorParameter(MPC_AuroraLow, With(Style.Aurora.LowColor, ArcDistance));
		Clock.SetVectorParameter(MPC_AuroraHigh, With(Style.Aurora.HighColor, FMath::Max(Style.Aurora.ArcWidth * Au.Size, 1.0f)));
		const FDreamSkyAurora& AS = Style.Aurora;
		Clock.SetVectorParameter(MPC_AuroraShape, FLinearColor(FMath::Max(AS.RibbonLength, 10.0f), FMath::Max(AS.RibbonWidth, 10.0f), FMath::Max(AS.RibbonSharpness, 1.0f), FMath::Max(AS.RaySpacing, 1.0f)));
		Clock.SetVectorParameter(MPC_AuroraShape2, FLinearColor(FMath::Max(AS.RayContrast, 0.0f), FMath::Max(AS.UpwardFade, 0.1f), FMath::Clamp(AS.ToneLevel1, 0.0f, 1.0f), FMath::Clamp(AS.ToneLevel2, 0.0f, 1.0f)));
		Clock.SetVectorParameter(MPC_AuroraShape3, FLinearColor(AS.LowerEdge, FMath::Max(AS.TopAltitude, AS.LowerEdge + 10.0f), FMath::Max(AS.EdgeBand, 0.0f), FMath::Max(AS.OvalWidth, 0.5f)));
		Clock.SetVectorParameter(MPC_AuroraTones, FLinearColor(Style.Aurora.ToneStep1, Style.Aurora.ToneStep2, Style.Aurora.ToneStep3, FMath::Max(Style.Aurora.ToneSoftness, 0.0f)));
	}
	// The eclipses: the moon on the sun (and the corona near totality), the umbra on the moon.
	{
		const float Corona = FMath::Max(Style.Eclipse.Corona * Directed[int32(EDreamSkyDirected::Eclipse)].Strength, 0.0f)
			* FMath::SmoothStep(0.96f, 1.0f, Look.SolarEclipse);
		Clock.SetVectorParameter(MPC_Eclipse, FLinearColor(Look.SolarEclipse, float(Look.SolarEclipseOffset.X), float(Look.SolarEclipseOffset.Y), Corona));
		Clock.SetVectorParameter(MPC_LunarEclipse, FLinearColor(Look.LunarEclipse, float(Look.LunarEclipseOffset.X), float(Look.LunarEclipseOffset.Y),
			float(DreamSky::Eclipse::UmbraRadius / DreamSky::Eclipse::MoonRadius)));
		// The disk in the umbra in BloodMoonColor, darker and redder than the light it sends down (the eye sees the
		// deepest of the copper): the default's disk copper times the colour against the default's, channel by channel,
		// so the default style's moon is as it was to the bit.
		const FLinearColor& Blood = Style.Eclipse.BloodMoonColor;
		Clock.SetVectorParameter(MPC_BloodMoon, FLinearColor(0.42f * (Blood.R / 1.0f), 0.12f * (Blood.G / 0.42f), 0.06f * (Blood.B / 0.25f), 1.0f));
	}
	// The night's own glow, and a city's light from the horizon (weather haze spreading it further up and brighter).
	{
		const float Night = UDreamSkyStyle::GlowNight(Applied.SunElevation);
		const FLinearColor Airglow = Style.NightGlow.Airglow * (FMath::Max(Look.AirglowScale, 0.0f) * Night);
		Clock.SetVectorParameter(MPC_NightGlow, With(Airglow, FMath::Max(Style.NightGlow.CloudUnderLight, 0.0f)));
		const float City = FMath::Max(Look.LightPollution, 0.0f) * Night * (1.0f + Look.Haze.A);
		const float Climb = FMath::Clamp(Style.NightGlow.Climb, 0.01f, 1.0f) * (1.0f + 1.5f * Look.Haze.A);
		Clock.SetVectorParameter(MPC_LightPollution, With(Style.NightGlow.LightPollutionColor * City, Climb));
	}

	// Drift: shapes per game hour along CloudDirection, from the world time, so a given moment always shows
	// the same clouds. Wrapped to keep the shader's float precision.
	const double Distance = FMath::Fmod(Clock.GetWorldSeconds() / 3600.0 * double(Style.CloudSpeed), 4096.0);
	const double Yaw = FMath::DegreesToRadians(double(Style.CloudDirection));
	// (y: how far the clouds read the weather off, cm; nothing between 0 and 10 m, which the shader takes for a value never
	// written.)
	const float EdgeWander = FMath::Clamp(Style.CloudEdgeWander, 0.0f, 2.5f);
	Clock.SetVectorParameter(MPC_Cloud0, FLinearColor(Look.CloudCoverage, EdgeWander >= 0.01f ? FMath::Max(EdgeWander * 100000.0f, 1000.0f) : 0.0f, Style.CloudScale, float(Style.CloudBands)));
	// z: how far the clouds have grown and dissolved (the formation noise's phase, from the world time as well).
	Clock.SetVectorParameter(MPC_Cloud1, FLinearColor(float(FMath::Cos(Yaw) * Distance), float(FMath::Sin(Yaw) * Distance),
		DreamSky::CloudFormation(Clock.GetWorldSeconds(), Style.CloudFormationSpeed),
		DreamSky::StormCellClock(Clock.GetWorldSeconds(), Style.StormCellLife, CVarDreamSkyStormCellStage.GetValueOnGameThread())));
	const float Grown = FMath::Lerp(1.0f, DreamSky::CumulusGrowthAt(Clock.GetTimeOfDay(), Applied.SunElevation, Style.CloudEveningFrom, Style.CloudEveningGrowth), FMath::Clamp(Style.CloudDiurnal, 0.0f, 1.0f));
	// (w: 1 more than how far a sheet's steep edge is kept low; less than 1 is a value never written.)
	Clock.SetVectorParameter(MPC_Cloud2, FLinearColor(Grown, Style.CloudErosion, Style.CloudDetail, 1.0f + FMath::Clamp(Style.CloudSheetEdge, 0.0f, 1.0f)));
	// What the style asks of the clouds' shape (DDW_CloudShape): x how whole the evening's cumulus stand (the style's
	// strength by how far into its evening the hour and the sun are), y a shower's towers, z a storm tower's turrets, w a
	// deck's swells.
	{
		const float ForcedEvening = CVarDreamSkyEveningCoherence.GetValueOnGameThread();
		const float Evening = FMath::Clamp(ForcedEvening >= 0.0f ? ForcedEvening : Style.CloudEveningCoherence, 0.0f, 1.0f)
			* DreamSky::CumulusEveningAt(Clock.GetTimeOfDay(), Applied.SunElevation, Style.CloudEveningFrom);
		const float Forced = CVarDreamSkyShowerTowers.GetValueOnGameThread();
		const float ForcedBillow = CVarDreamSkyTowerBillow.GetValueOnGameThread();
		const float ForcedRelief = CVarDreamSkyDeckRelief.GetValueOnGameThread();
		Clock.SetVectorParameter(MPC_CloudShape, FLinearColor(Evening, FMath::Clamp(Forced >= 0.0f ? Forced : Style.CloudShowerTowers, 0.0f, 1.0f),
			FMath::Clamp(ForcedBillow >= 0.0f ? ForcedBillow : Style.CloudTowerBillow, 0.0f, 1.0f),
			FMath::Clamp(ForcedRelief >= 0.0f ? ForcedRelief : Style.CloudDeckRelief, 0.0f, 1.0f)));
	}
	// The rain near the view (DDW_RainCurtain): how thick, its lean, how far it breaks into curtains, and the world clock
	// its streaks fall by (wrapped to keep the shader's float precision; it stops with the clock).
	{
		const float Forced = CVarDreamSkyRainCurtains.GetValueOnGameThread();
		Clock.SetVectorParameter(MPC_RainCurtain, FLinearColor(FMath::Clamp(Forced >= 0.0f ? Forced : Style.CloudRainCurtains, 0.0f, 2.0f),
			FMath::Clamp(Style.CloudRainLean, 0.0f, 1.5f), FMath::Clamp(Style.CloudRainSheets, 0.0f, 1.0f),
			float(FMath::Fmod(Clock.GetWorldSeconds(), 3600.0))));
	}
	Clock.SetVectorParameter(MPC_Cloud3, FLinearColor(Style.CloudVisibility, Style.CloudHazeHeight, Look.HighCover, Style.CloudHighAltitude));
	// The clouds clearing round the sun and the moon (the renderer and the dome read it).
	{
		const float Forced = CVarDreamSkyCloudClearing.GetValueOnGameThread();
		const float Scale = Forced >= 0.0f ? Forced : 1.0f;
		Clock.SetVectorParameter(MPC_CloudClearing, FLinearColor(FMath::Clamp(Look.SunClearing * Scale, 0.0f, 1.0f), FMath::Clamp(Look.MoonClearing * Scale, 0.0f, 1.0f),
			Look.ClearingRadius, Look.ClearingExponent));
	}
	// The tornadoes' funnel clouds nearest the view (the renderer draws them).
	{
		FLinearColor Funnel[DreamSky::Funnels::MaxFunnels];
		FLinearColor Shape[DreamSky::Funnels::MaxFunnels];
		const FVector View = Clock.HasViewLocation() ? Clock.GetViewLocation() : FVector::ZeroVector;
		FLinearColor Decay;
		DreamSky::Funnels::Pack(Clock.GetVortices(), View, Clock.GetWorldSeconds(), Clock.GetTimeScale(), Funnel, Shape, Decay);
		for (int32 i = 0; i < DreamSky::Funnels::MaxFunnels; ++i)
		{
			Clock.SetVectorParameter(MPC_Funnel[i], Funnel[i]);
			Clock.SetVectorParameter(MPC_FunnelShape[i], Shape[i]);
		}
		Clock.SetVectorParameter(MPC_FunnelDecay, Decay);
	}
	// The flat clouds, while the dome draws them instead of the renderer.
	{
		const FDreamSkyFlatClouds& F = Style.FlatClouds;
		// (A look of their own: toon in tones, the style's own or as many as the clouds' bands; otherwise smooth.)
		auto TonesOf = [&](const TOptional<EDreamSkyCloudLook>& FlatLook)
		{
			return !FlatLook ? F.Tones : *FlatLook == EDreamSkyCloudLook::Toon ? (F.Tones >= 2 ? F.Tones : FMath::Clamp(Style.CloudBands, 2, 4)) : 0;
		};
		const int32 Tones = TonesOf(ResolveLayerLook(EDreamSkyLayer::FlatClouds));
		DissolveFrom.Y = float(FMath::Clamp(TonesOf(ResolveLayerLookFrom(EDreamSkyLayer::FlatClouds)), 0, 4));
		DissolveFrom.X = LookMix;
		Clock.SetVectorParameter(MPC_LayerLooksDissolve, FLinearColor(DissolveFrom.X, DissolveFrom.Y, DissolveFrom.Z, DissolveFrom.W));
		Clock.SetVectorParameter(MPC_FlatClouds, FLinearColor(bFlatClouds ? FMath::Clamp(F.Opacity, 0.0f, 1.0f) : 0.0f, float(FMath::Clamp(Tones, 0, 4)),
			FMath::Max(F.Scale, 0.1f), FMath::Clamp(F.ShadowStrength, 0.0f, 1.0f)));
	}
	// Meteors and satellites: the sporadic ones, the shower of the date streaking from its radiant (as high as it stands:
	// none with it under the horizon), as dark as the night is.
	{
		const FDreamSkyMeteors& MS = Style.Meteors;
		const FDreamSkyDirecting& Md = Directed[int32(EDreamSkyDirected::Meteors)];
		MeteorShower = Style.EvaluateMeteorShower(Clock.GetDateTime());
		// (Waived: a shower whatever the date, as strong as the year's strongest -- its radiant too if the date has none.)
		const float Waived = FMath::Clamp(Md.Waive, 0.0f, 1.0f) * FMath::Clamp(Md.Presence, 0.0f, 1.0f);
		if (Waived > 0.0f)
		{
			const FDreamSkyMeteorShower* Strongest = nullptr;
			for (const FDreamSkyMeteorShower& S : MS.Showers)
			{
				Strongest = !Strongest || S.ZenithalHourlyRate > Strongest->ZenithalHourlyRate ? &S : Strongest;
			}
			if (Strongest && Waived * Strongest->ZenithalHourlyRate > MeteorShower.ZenithalHourlyRate)
			{
				if (MeteorShower.ZenithalHourlyRate <= 0.0f)
				{
					MeteorShower.Name = Strongest->Name;
					MeteorShower.RightAscension = Strongest->RightAscension;
					MeteorShower.Declination = Strongest->Declination;
				}
				MeteorShower.ZenithalHourlyRate = Waived * Strongest->ZenithalHourlyRate;
			}
		}
		using DreamWorld::Celestial::DirectionFromAngles;
		const FDreamCelestialSettings& Settings = Clock.GetCelestialSettings();
		const double Latitude = FMath::Clamp(Settings.Latitude, -89.9, 89.9);
		const FVector Pole = DirectionFromAngles(Latitude, 0.0, Settings.NorthYaw);
		const FVector Meridian = DirectionFromAngles(90.0 - Latitude, 180.0, Settings.NorthYaw);
		const FVector East = DirectionFromAngles(0.0, 90.0, Settings.NorthYaw);
		const double Hour = FMath::DegreesToRadians(double(Clock.GetCelestial().StarRotation));
		const FVector Equinox = FMath::Cos(Hour) * Meridian - FMath::Sin(Hour) * East;
		// (The catalogue stars' frame: x the equinox, z the pole, y = x cross z.)
		const FVector X = (Equinox - Pole * FVector::DotProduct(Equinox, Pole)).GetSafeNormal();
		const FVector Y = FVector::CrossProduct(X, Pole);
		const double Ra = FMath::DegreesToRadians(double(MeteorShower.RightAscension));
		const double Dec = FMath::DegreesToRadians(double(MeteorShower.Declination));
		// (Placed: the radiant where it is directed; otherwise among the stars, turned with them.)
		FVector Radiant = StarTurn.RotateVector((FMath::Cos(Dec) * (FMath::Cos(Ra) * X + FMath::Sin(Ra) * Y) + FMath::Sin(Dec) * Pole).GetSafeNormal());
		if (Md.Frame != EDreamSkyPlaceFrame::Physical)
		{
			const double Bearing = double(Md.Azimuth) + (Md.Frame == EDreamSkyPlaceFrame::FromLight ? double(DreamSky::SunSplit::PictureAzimuth(Clock.GetCelestial(), Clock.GetCelestialSettings().NorthYaw)) : 0.0);
			Radiant = DirectionFromAngles(FMath::Clamp(double(Md.Elevation), -90.0, 90.0), Bearing, Settings.NorthYaw);
		}
		// (The dark it needs, kept seeable; the air and the cloud as far as its directing asks them.)
		const float Night = Md.bKeepSeeable ? UDreamSkyStyle::AuroraNight(Applied.SunElevation) : 1.0f;
		const float Through = FMath::Lerp(FMath::Min(NightThrough * FMath::Max(Md.Gain, 1.0f), 1.0f), 1.0f, FMath::Clamp(Md.Waive, 0.0f, 1.0f));
		const float Dark = MS.bEnabled ? Night * Through : 0.0f;
		const float Forced = CVarDreamSkyMeteors.GetValueOnGameThread();
		const float Detail = CVarDreamSkySkyDetail.GetValueOnGameThread() >= 2 ? 1.0f : 0.0f;
		const float Scale = (Forced >= 0.0f ? Forced : FMath::Max(MS.RateScale * Md.Strength, 0.0f)) * FMath::Max(Look.Meteors, 0.0f) * Dark * Detail;
		const float Sporadic = FMath::Max(MS.SporadicPerHour, 0.0f) * Scale;
		const float Shower = MeteorShower.ZenithalHourlyRate * FMath::Max(float(Radiant.Z), 0.0f) * Scale;
		MeteorRate = Sporadic + Shower;
		{
			FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Meteors)];
			W.Begin();
			if (Forced >= 0.0f)
			{
				W.Set(EDreamSkyWhy::Forced, Forced > 0.0f ? 1.0f : 0.0f);
			}
			else
			{
				W.Set(EDreamSkyWhy::Switch, MS.bEnabled && MS.RateScale * Md.Strength > 0.0f ? 1.0f : 0.0f);
			}
			W.Set(EDreamSkyWhy::Quality, Detail);
			W.Set(EDreamSkyWhy::Presence, Look.Meteors);
			W.Set(EDreamSkyWhy::Hours, Night);
			W.Set(EDreamSkyWhy::NightThrough, Through);
			// (They are drawn as bright as the stars are: MPC_Meteors.z.)
			W.Set(EDreamSkyWhy::SkyBright, 4.0f * Look.StarIntensity);
			W.Shown = W.Get(EDreamSkyWhy::Forced) * W.Get(EDreamSkyWhy::Switch) * Detail * W.Get(EDreamSkyWhy::Presence) * Night * Through
				* W.Get(EDreamSkyWhy::SkyBright);
		}
		const float Satellites = MS.bEnabled ? FMath::Max(MS.SatellitesPerHour, 0.0f) * FMath::Max(Look.Meteors, 0.0f) * (Forced >= 0.0f ? Forced : 1.0f) * Detail * Through : 0.0f;
		Clock.SetVectorParameter(MPC_Meteors, FLinearColor(Sporadic, Shower, FMath::Max(MS.Brightness, 0.0f) * FMath::Max(Look.StarIntensity, 0.0f), Satellites));
		Clock.SetVectorParameter(MPC_MeteorRadiant, FLinearColor(float(Radiant.X), float(Radiant.Y), float(Radiant.Z), FMath::Max(MS.SatelliteBrightness, 0.0f) * FMath::Max(Look.StarIntensity, 0.0f)));
		Clock.SetVectorParameter(MPC_MeteorLook, With(MS.Color, FMath::Max(MS.TrailLength * Md.Size, 0.2f)));
	}
	// Noctilucent clouds, as present as the world (or a modifier) says, in the deep twilight.
	{
		const FDreamSkyNoctilucent& N = Style.Noctilucent;
		// (Directed: the haze and the cloud as far as asked; the deep twilight while they keep seeable.)
		const FDreamSkyDirecting& Nd = Directed[int32(EDreamSkyDirected::Noctilucent)];
		const float Twilight = Nd.bKeepSeeable ? UDreamSkyStyle::NoctilucentTwilight(Applied.SunElevation) : 1.0f;
		const float Through = FMath::Lerp(FMath::Min(NightThrough * FMath::Max(Nd.Gain, 1.0f), 1.0f), 1.0f, FMath::Clamp(Nd.Waive, 0.0f, 1.0f));
		const float Strength = N.bEnabled && CVarDreamSkySkyDetail.GetValueOnGameThread() >= 2
			? FMath::Max(Look.Noctilucent, 0.0f) * Twilight * FMath::Max(N.Brightness * Nd.Strength, 0.0f) * Through : 0.0f;
		{
			FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Noctilucent)];
			W.Begin();
			W.Set(EDreamSkyWhy::Switch, N.bEnabled && N.Brightness * Nd.Strength > 0.0f ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::Quality, CVarDreamSkySkyDetail.GetValueOnGameThread() >= 2 ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::Presence, Look.Noctilucent);
			W.Set(EDreamSkyWhy::Hours, Twilight);
			W.Set(EDreamSkyWhy::NightThrough, Through);
			W.Shown = W.Get(EDreamSkyWhy::Switch) * W.Get(EDreamSkyWhy::Quality) * W.Get(EDreamSkyWhy::Presence) * Twilight * Through;
		}
		const float Wide = FMath::Max(Nd.Size, 0.1f);
		Clock.SetVectorParameter(MPC_Noctilucent, FLinearColor(Strength, FMath::Clamp(N.Altitude, 40.0f, 150.0f), FMath::Max(N.BandSpacing * Wide, 1.0f), FMath::Max(N.Drift, 0.0f)));
		Clock.SetVectorParameter(MPC_NoctilucentColor, With(N.Color, FMath::Max(N.BillowSpacing * Wide, 0.5f)));
	}
	// The earth's shadow and the Belt of Venus over the style's gradient (the physical sky has its own).
	{
		const FDreamSkyEarthShadow& E = Style.EarthShadow;
		Clock.SetVectorParameter(MPC_EarthShadow, With(E.ShadowTint, FMath::Max(E.Height, 0.5f)));
		Clock.SetVectorParameter(MPC_EarthBelt, With(E.BeltTint, E.bEnabled ? FMath::Clamp(E.Strength, 0.0f, 1.0f) : 0.0f));
	}
	// Which of the rarer optics the day brings (the world's seed, the date).
	{
		using EWhich = FDreamSkyOpticsDays::EWhich;
		FDreamSkyOpticsDays Days = Style.OpticsDays;
		const int32 Forced = CVarDreamSkyOpticsDays.GetValueOnGameThread();
		Days.bEnabled = Forced >= 0 ? Forced > 0 : Days.bEnabled;
		const int32 Day = int32(Clock.GetDateTime().GetDate().GetTicks() / ETimespan::TicksPerDay);
		for (int32 Index = 0; Index < int32(EWhich::Num); ++Index)
		{
			OpticsToday[Index] = Days.Draw(Clock.GetSeed(), Day, EWhich(Index));
		}
	}
	using EOptic = FDreamSkyOpticsDays::EWhich;
	// The ice halos under a sheet of high cloud, the corona in thinner cloud (the dome hides both under a closing overcast).
	{
		const FDreamSkyHalos& H = Style.Halos;
		// (The high cloud and the day's draw as far as their directing asks them.)
		const FDreamSkyDirecting& Ha = Directed[int32(EDreamSkyDirected::Halos)];
		FVector2f Shows = Style.EvaluateHaloPresence(Look.HighCover);
		Shows = H.bEnabled ? FVector2f(Ha.Gate(Shows.X), Ha.Gate(Shows.Y)) : Shows;
		const FVector2f Gated = Shows;
		Shows *= (CVarDreamSkySkyDetail.GetValueOnGameThread() >= 1 ? 1.0f : 0.0f);
		auto Today = [this, &Ha](EOptic Which) { return Ha.Today(GetOpticsToday(Which)); };
		{
			FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Halos)];
			W.Begin();
			W.Set(EDreamSkyWhy::Switch, H.bEnabled && Ha.Strength > 0.0f ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::Quality, CVarDreamSkySkyDetail.GetValueOnGameThread() >= 1 ? 1.0f : 0.0f);
			W.Set(EDreamSkyWhy::HighCloud, FMath::Max(Gated.X, Gated.Y));
			// (Any of them the day brings.)
			W.Set(EDreamSkyWhy::Today, FMath::Max(FMath::Max3(Today(EOptic::Halo22), Today(EOptic::SunDogs), Today(EOptic::Corona)),
				FMath::Max(Today(EOptic::Halo46), Today(EOptic::CircumzenithalArc))));
			W.Shown = W.Get(EDreamSkyWhy::Switch) * W.Get(EDreamSkyWhy::Quality) * W.Get(EDreamSkyWhy::HighCloud) * W.Get(EDreamSkyWhy::Today);
		}
		const float Bright = FMath::Max(Ha.Strength, 0.0f);
		const float Wide = FMath::Max(Ha.Size, 0.1f);
		Clock.SetVectorParameter(MPC_Halo, FLinearColor(FMath::Max(H.Intensity, 0.0f) * Bright * Shows.X * Today(EOptic::Halo22),
			FMath::Max(H.SunDogs, 0.0f) * Bright * Shows.X * Today(EOptic::SunDogs),
			FMath::Max(H.Corona, 0.0f) * Bright * Shows.Y * Today(EOptic::Corona), FMath::Clamp(H.Milkiness, 0.0f, 1.0f) * Shows.X));
		Clock.SetVectorParameter(MPC_Halo2, FLinearColor(FMath::Clamp(H.Radius, 10.0f, 40.0f), FMath::Max(H.Width * Wide, 0.2f), FMath::Max(H.CoronaRadius, 0.5f),
			FMath::Max(Style.MoonDiskSize * Look.MoonDiskScale, 0.0f)));
		// (The 46 degree halo, and the circumzenithal arc as strongly as the light's height lets it show.)
		const float LightHeight = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(DreamSky::SunSplit::PictureLight(Applied, Clock.GetCelestial()).Z), -1.0f, 1.0f)));
		Clock.SetVectorParameter(MPC_Halo3, FLinearColor(FMath::Max(H.Halo46, 0.0f) * Bright * Shows.X * Today(EOptic::Halo46),
			FMath::Max(H.CircumzenithalArc, 0.0f) * Bright * Shows.X * UDreamSkyStyle::CircumzenithalArcStrength(LightHeight) * Today(EOptic::CircumzenithalArc),
			FMath::Max(H.Halo46Width * Wide, 0.2f), FMath::Max(H.ArcSpread, 5.0f)));
	}
	// Iridescent clouds: the sun up, its thin cloud near it (the shaders find the thin cloud).
	{
		const FDreamSkyIridescence& I = Style.Iridescence;
		// (Directed: the day's draw as far as asked; the sun up while it keeps seeable.)
		const FDreamSkyDirecting& Ir = Directed[int32(EDreamSkyDirected::Iridescence)];
		const float Forced = CVarDreamSkyIridescence.GetValueOnGameThread();
		const float Strength = Forced >= 0.0f ? Forced : (I.bEnabled ? FMath::Max(I.Intensity * Ir.Strength, 0.0f) : 0.0f);
		const float SunUp = Ir.bKeepSeeable ? FMath::SmoothStep(-1.0f, 2.0f, Clock.GetCelestial().AirSunElevation) : 1.0f;
		{
			FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::Iridescence)];
			W.Begin();
			if (Forced >= 0.0f)
			{
				W.Set(EDreamSkyWhy::Forced, Forced > 0.0f ? 1.0f : 0.0f);
			}
			else
			{
				W.Set(EDreamSkyWhy::Switch, Strength > 0.0f ? 1.0f : 0.0f);
			}
			W.Set(EDreamSkyWhy::Hours, SunUp);
			W.Set(EDreamSkyWhy::Today, Ir.Today(GetOpticsToday(EOptic::Iridescence)));
			// (The thin cloud near the sun it needs is found in the shaders.)
			W.bThinCloudInShader = true;
			W.Shown = W.Get(EDreamSkyWhy::Forced) * W.Get(EDreamSkyWhy::Switch) * SunUp * W.Get(EDreamSkyWhy::Today);
		}
		// (y: how much of their colour the halos and the iridescence give up, the style's OpticsSaturation.)
		Clock.SetVectorParameter(MPC_Iridescence, FLinearColor(Strength * SunUp * Ir.Today(GetOpticsToday(EOptic::Iridescence)),
			1.0f - FMath::Clamp(Style.OpticsSaturation, 0.0f, 1.0f), FMath::Max(I.Radius * Ir.Size, 1.0f), FMath::Max(I.Bands, 0.05f)));
	}
	// The sun pillar: a low light in the cold air's ice.
	{
		const FDreamSkySunPillar& P = Style.SunPillar;
		const FDreamWorldEnvironment& Env = Clock.GetEnvironment();
		const float Elevation = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(DreamSky::SunSplit::PictureLight(Applied, Clock.GetCelestial()).Z), -1.0f, 1.0f)));
		const FDreamSkyDirecting& Pd = Directed[int32(EDreamSkyDirected::SunPillar)];
		FDreamSkyWhy& W = Why[int32(EDreamSkyDirected::SunPillar)];
		W.Begin();
		SunPillar = Env.bActive
			? P.Evaluate(Elevation, Look.HighCover, Env.Temperature, Env.Fog, Env.Precipitation * Env.SnowRatio, Env.CloudCoverage, &Pd, &W)
			: P.Evaluate(Elevation, Look.HighCover, 15.0f, 0.0f, 0.0f, Look.CloudCoverage, &Pd, &W);
		const float Shown = SunPillar * (CVarDreamSkySkyDetail.GetValueOnGameThread() >= 1 ? 1.0f : 0.0f);
		const float Forced = CVarDreamSkySunPillar.GetValueOnGameThread();
		const float Intensity = Forced >= 0.0f ? Forced : FMath::Max(P.Intensity * Pd.Strength, 0.0f);
		W.Set(EDreamSkyWhy::Quality, CVarDreamSkySkyDetail.GetValueOnGameThread() >= 1 ? 1.0f : 0.0f);
		if (Forced >= 0.0f)
		{
			W.Set(EDreamSkyWhy::Forced, Forced > 0.0f ? 1.0f : 0.0f);
		}
		else if (P.bEnabled)
		{
			W.Set(EDreamSkyWhy::Switch, Intensity > 0.0f ? 1.0f : 0.0f);
		}
		W.Set(EDreamSkyWhy::Today, Pd.Today(GetOpticsToday(EOptic::SunPillar)));
		W.Shown = Shown * W.Get(EDreamSkyWhy::Forced) * W.Get(EDreamSkyWhy::Switch) * W.Get(EDreamSkyWhy::Today);
		Clock.SetVectorParameter(MPC_SunPillar, FLinearColor(Intensity * Shown * Pd.Today(GetOpticsToday(EOptic::SunPillar)), FMath::Max(P.Height * Pd.Size, 0.5f),
			FMath::Max(P.Depth, 0.0f), FMath::Max(P.Width, 0.1f)));
	}
	// The light pillars over the lamps: drawn in the glare pass, which reckons them each frame as here.
	DreamSky::LensGlare::PillarStrength(Style, Clock, &Directed[int32(EDreamSkyDirected::LightPillars)], &Why[int32(EDreamSkyDirected::LightPillars)]);
	Clock.SetVectorParameter(MPC_CloudLit, With(Look.CloudLit, Style.CloudRim));
	Clock.SetVectorParameter(MPC_CloudShadow, With(Look.CloudShadow, Style.CloudOpacity));
	// w: 1 while the sky cloud renderer draws the clouds (the dome's sky light capture then shows its panorama), 0 while
	// none are drawn.
	Clock.SetVectorParameter(MPC_CloudLayer, FLinearColor(Style.CloudLayerHeight, Look.CloudDarkness, Style.StormCloudDarkening, bRendererDrawsClouds ? 1.0f : 0.0f));
	Clock.SetVectorParameter(MPC_SkyExtra, FLinearColor(Style.CloudSkyTint, Style.CloudSunGlow, Style.SunDiskInSkyLight, Applied.FlashGain));
	Clock.SetVectorParameter(MPC_SkyHaze, Look.Haze);
	Clock.SetVectorParameter(MPC_SkyModClouds, FLinearColor(1.0f - Look.CloudCoverageKept, Look.CloudCoverageAdded, 1.0f - Look.CloudDarknessKept, Look.CloudDarknessAdded));

	const FVector& L = Applied.MainLightDirection;
	// (The materials read no light function: the overcast dims their sun here when the sun light was left whole.)
	Clock.SetVectorParameter(MPC_MainLight, FLinearColor(float(L.X), float(L.Y), float(L.Z),
		Applied.MainLightIlluminance * (Applied.bMainLightIsMoon ? 1.0f : Applied.SunOvercastScale)));
	DreamSky::SunSplit::WriteAirLight(Clock, Applied);
	Clock.SetVectorParameter(MPC_MainLightColor, With(Applied.MainLightColor, Applied.bMainLightIsMoon ? 1.0f : 0.0f));
	Clock.SetVectorParameter(MPC_AmbientSky, With(Applied.AmbientSky, 0.0f));
	Clock.SetVectorParameter(MPC_AmbientEquator, With(Applied.AmbientEquator, 0.0f));
	Clock.SetVectorParameter(MPC_AmbientGround, With(Applied.AmbientGround, 0.0f));
	Clock.SetVectorParameter(MPC_DayPhase, FLinearColor(Applied.DayPhase.Day, Applied.DayPhase.Twilight, Applied.DayPhase.Night, Applied.SunElevation / 90.0f));
}

void UDreamSkySubsystem::LogLighting(UDreamWorldSubsystem& Clock)
{
	const float Every = CVarDreamSkyLogLighting.GetValueOnGameThread();
	const double Now = FPlatformTime::Seconds();
	if (Every <= 0.0f || Now - LastLightingLog < double(Every))
	{
		return;
	}
	LastLightingLog = Now;
	const FDreamWorldEnvironment& Env = Clock.GetEnvironment();
	const FDreamViewOcclusion& Indoors = Clock.GetViewOcclusion();
	UE_LOG(LogDreamSky, Display,
		TEXT("Lighting: EV100 %.2f | sun %.0f lx, moon %.2f lx, sky light %.2f | fog %.6f (%.2f, %.2f, %.2f), haze %.2f | interior %.2f overhead %.2f | flash %.2f x%.1f")
		TEXT(" | weather %s: cover %.2f dark %.2f rain %.2f fog %.2f dust %.2f %.1f C | light %.1f deg, high cover %.2f | bow %.2f glory %.2f pillar %.2f"),
		Applied.ExposureEV100, Applied.SunIlluminance, Applied.MoonIlluminance, Applied.SkyLightIntensity,
		Applied.FogDensity, Applied.FogColor.R, Applied.FogColor.G, Applied.FogColor.B, Look.Haze.A,
		Indoors.Interior, Indoors.Overhead, Env.LightningFlash, Applied.FlashGain,
		Env.bActive ? TEXT("on") : TEXT("off"), Env.CloudCoverage, Env.CloudDarkness, Env.Precipitation, Env.Fog, Env.Dust, Env.Temperature,
		FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(float(Applied.MainLightDirection.Z), -1.0f, 1.0f))), Look.HighCover,
		Rainbow, GetGlory(), SunPillar);
}

bool UDreamSkySubsystem::RecaptureIfChanged()
{
	ADreamSky* Sky = GetSky();
	if (!Sky || Sky->bRealTimeSkyCapture || !bHasApplied)
	{
		return false;
	}
	auto Moved = [](const FLinearColor& A, const FLinearColor& B)
	{
		const float Scale = FMath::Max3(A.R, A.G, FMath::Max(A.B, 1.0e-3f));
		return FMath::Max3(FMath::Abs(A.R - B.R), FMath::Abs(A.G - B.G), FMath::Abs(A.B - B.B)) > 0.02f * Scale;
	};
	if (!Moved(Look.Zenith, CapturedZenith) && !Moved(Look.Horizon, CapturedHorizon) && FMath::Abs(Look.Haze.A - CapturedHaze) <= 0.02f)
	{
		return false;
	}
	CapturedZenith = Look.Zenith;
	CapturedHorizon = Look.Horizon;
	CapturedHaze = Look.Haze.A;
	Sky->RecaptureSkyLight();
	return true;
}
