// Copyright DreamMoon. All Rights Reserved.

#include "DreamWeatherFXSubsystem.h"
#include "DreamWeatherFog.h"
#include "DreamWeatherFXSettings.h"
#include "DreamSky.h"
#include "DreamSkyStyle.h"
#include "DreamSkySubsystem.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "DreamWeatherSubsystem.h"
#include "DreamWeatherTypes.h"
#include "DreamWindSubsystem.h"
#include "DreamWorldSubsystem.h"

#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "DreamWindCameraShake.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraSystem.h"

#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DreamWeatherFXSubsystem)

DECLARE_CYCLE_STAT(TEXT("DreamWeather Precipitation"), STAT_DreamWeatherPrecipitation, STATGROUP_Game);
DEFINE_LOG_CATEGORY_STATIC(LogDreamWeatherFX, Log, All);

namespace DreamWeatherFX
{
	static const FName Paths(TEXT("User.Paths"));
	static const FName Starts(TEXT("User.Starts"));
	static const FName Normals(TEXT("User.Normals"));
	static const FName DropRate(TEXT("User.DropRate"));
	static TAutoConsoleVariable<float> CVarParticleDensity(
		TEXT("DreamWeather.ParticleDensity"), 1.0f,
		TEXT("How many of the weather's particles (rain, snow, dust, their splashes) are spawned, of the style's (the quality levels set it)."),
		ECVF_Scalability);
	static const FName SplashRate(TEXT("User.SplashRate"));
	static const FName Anywhere(TEXT("User.Anywhere"));
	static const FName Presence(TEXT("User.Presence"));

	/** How the layer looks, from the settings, as its effect's user parameters (their defaults in the effects are the settings'). */
	static void SetLookParameters(UNiagaraComponent& Effect, int32 Index, const UDreamWeatherFXSettings& S)
	{
		static const FName Tint(TEXT("User.Tint"));
		static const FName SplashSize(TEXT("User.SplashSize"));
		if (Index == UDreamWeatherFXSubsystem::RainLayer)
		{
			Effect.SetVariableFloat(TEXT("User.DropWidth"), S.RainLook.Width);
			Effect.SetVariableFloat(TEXT("User.DropLength"), S.RainLook.Length);
			Effect.SetVariableFloat(SplashSize, S.RainLook.SplashSize);
			Effect.SetVariableLinearColor(Tint, S.RainLook.Color);
		}
		else if (Index == UDreamWeatherFXSubsystem::SleetLayer)
		{
			Effect.SetVariableFloat(TEXT("User.StreakWidth"), S.SleetLook.Width);
			Effect.SetVariableFloat(TEXT("User.StreakLength"), S.SleetLook.Length);
			Effect.SetVariableFloat(SplashSize, S.SleetLook.SplashSize);
			Effect.SetVariableLinearColor(Tint, S.SleetLook.Color);
		}
		else if (Index == UDreamWeatherFXSubsystem::SnowLayer)
		{
			Effect.SetVariableFloat(TEXT("User.FlakeSize"), S.SnowLook.Size);
			Effect.SetVariableFloat(TEXT("User.Sway"), S.SnowLook.Sway);
			Effect.SetVariableLinearColor(Tint, S.SnowLook.Color);
		}
		else if (Index == UDreamWeatherFXSubsystem::HailLayer)
		{
			Effect.SetVariableFloat(TEXT("User.PelletSize"), S.HailLook.Size);
			Effect.SetVariableFloat(TEXT("User.PelletStretch"), S.HailLook.Stretch);
			Effect.SetVariableLinearColor(Tint, S.HailLook.Color);
		}
		else if (Index == UDreamWeatherFXSubsystem::DustLayer)
		{
			Effect.SetVariableFloat(TEXT("User.MoteSize"), S.DustLook.MoteSize);
			Effect.SetVariableFloat(TEXT("User.PuffSize"), S.DustLook.PuffSize);
			Effect.SetVariableLinearColor(Tint, S.DustLook.Color);
			Effect.SetVariableLinearColor(TEXT("User.PuffTint"), S.DustLook.PuffColor);
		}
	}

	static const TCHAR* LayerName(int32 Index)
	{
		static const TCHAR* Names[] = { TEXT("Rain"), TEXT("Snow"), TEXT("Dust"), TEXT("Hail"), TEXT("Sleet") };
		return Index >= 0 && Index < UE_ARRAY_COUNT(Names) ? Names[Index] : TEXT("?");
	}

	/** Seconds an effect stays alive after its precipitation stopped (its last drops finish falling). */
	static constexpr float IdleSecondsBeforeDeactivate = 8.0f;

	/** How fast the dust already in the air follows the weather (Presence per second): its particles live 20 s, the
	 *  haze they make must end with the storm. */
	static constexpr float PresenceRate = 2.0f;
}

UDreamWeatherFXSettings::UDreamWeatherFXSettings()
{
	Rain.System = FSoftObjectPath(TEXT("/DreamDynamicWorld/Weather/Effects/NS_DreamRain.NS_DreamRain"));
	Rain.MaxParticles = 36000;
	Rain.Lifetime = 3.0f;
	Snow.System = FSoftObjectPath(TEXT("/DreamDynamicWorld/Weather/Effects/NS_DreamSnow.NS_DreamSnow"));
	Snow.MaxParticles = 60000;
	Snow.Lifetime = 20.0f;
	Snow.DropsPerSecond = 3000.0f;
	Snow.SplashesPerSecond = 0.0f;
	Snow.FallSpeed = 130.0f;
	Snow.WindDrift = 0.8f;
	Snow.MaxSlant = 2.0f;
	LightningBolt = FSoftObjectPath(TEXT("/DreamDynamicWorld/Weather/Effects/NS_DreamLightningBolt.NS_DreamLightningBolt"));
	Dust.System = FSoftObjectPath(TEXT("/DreamDynamicWorld/Weather/Effects/NS_DreamDust.NS_DreamDust"));
	Dust.DropsPerSecond = 2500.0f;
	Dust.MaxParticles = 30000;
	Dust.Lifetime = 20.0f;
	Dust.SplashesPerSecond = 0.0f;
	Dust.FallSpeed = 120.0f;
	Dust.WindDrift = 1.0f;
	Dust.MaxSlant = 12.0f;
	WindDebris = FSoftObjectPath(TEXT("/DreamDynamicWorld/Wind/Effects/NS_DreamWindLeaves.NS_DreamWindLeaves"));
	Hail.System = FSoftObjectPath(TEXT("/DreamDynamicWorld/Weather/Effects/NS_DreamHail.NS_DreamHail"));
	Hail.DropsPerSecond = 9000.0f;
	Hail.MaxParticles = 30000;
	Hail.Lifetime = 3.0f;
	Hail.SplashesPerSecond = 3000.0f;
	Hail.FallSpeed = 1800.0f;
	Hail.WindDrift = 0.05f;
	Hail.MaxSlant = 0.15f;
	Hail.WindResponse = 0.05f;
	Sleet.System = FSoftObjectPath(TEXT("/DreamDynamicWorld/Weather/Effects/NS_DreamSleet.NS_DreamSleet"));
	Sleet.DropsPerSecond = 5000.0f;
	Sleet.MaxParticles = 36000;
	Sleet.Lifetime = 6.0f;
	Sleet.SplashesPerSecond = 500.0f;
	Sleet.FallSpeed = 450.0f;
	Sleet.WindDrift = 0.45f;
	Sleet.MaxSlant = 1.0f;
	Sleet.WindResponse = 0.5f;
	SleetLook.Width = 3.5f;
	SleetLook.Length = 22.0f;
	SleetLook.SplashSize = 14.0f;
	SleetLook.Color = FLinearColor(0.85f, 0.88f, 0.92f, 0.7f);
	DiamondDust = FSoftObjectPath(TEXT("/DreamDynamicWorld/Weather/Effects/NS_DreamDiamondDust.NS_DreamDiamondDust"));
}

float UDreamWeatherFXSubsystem::BelowClouds(float ViewZ, float CloudBase)
{
	return 1.0f - FMath::SmoothStep(CloudBase - 5000.0f, CloudBase, ViewZ);
}

float UDreamWeatherFXSubsystem::BudgetedRate(float Rate, float FallSeconds, float Lifetime, int32 MaxParticles)
{
	const float Lives = FMath::Max(FMath::Min(FallSeconds, Lifetime), 0.05f);
	return FMath::Clamp(Rate, 0.0f, float(FMath::Max(MaxParticles, 0)) / Lives);
}

float UDreamWeatherFXSubsystem::GetCloudBase() const
{
	const UWorld* World = GetWorld();
	const UDreamSkySubsystem* Sky = World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
	const ADreamSky* Actor = Sky ? Sky->GetSky() : nullptr;
	const UDreamSkyStyle* Style = Actor ? Actor->GetEffectiveStyle() : UDreamSkySubsystem::GetDefaultStyle();
	return Style ? Style->CloudLayerHeight : 60000.0f;
}

UDreamWeatherFXSubsystem* UDreamWeatherFXSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDreamWeatherFXSubsystem>() : nullptr;
}

bool UDreamWeatherFXSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Editor);
}

void UDreamWeatherFXSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Effects.SetNum(NumLayers);
	if (UDreamWeatherSubsystem* Weather = Collection.InitializeDependency<UDreamWeatherSubsystem>())
	{
		WeatherSubsystem = Weather;
		FrameHandle = Weather->OnWeatherFrame.AddUObject(this, &UDreamWeatherFXSubsystem::HandleWeatherFrame);
		StoppedHandle = Weather->OnWeatherStopped.AddUObject(this, &UDreamWeatherFXSubsystem::StopPrecipitation);
		Weather->OnLightningStrike.AddUniqueDynamic(this, &UDreamWeatherFXSubsystem::HandleLightningStrike);
	}
}

void UDreamWeatherFXSubsystem::Deinitialize()
{
	if (UDreamWeatherSubsystem* Weather = WeatherSubsystem.Get())
	{
		Weather->OnWeatherFrame.Remove(FrameHandle);
		Weather->OnWeatherStopped.Remove(StoppedHandle);
		Weather->OnLightningStrike.RemoveDynamic(this, &UDreamWeatherFXSubsystem::HandleLightningStrike);
	}
	for (FBolt& Bolt : Bolts)
	{
		if (UNiagaraComponent* Effect = Bolt.Effect.Get())
		{
			Effect->DestroyComponent();
		}
	}
	Bolts.Reset();
	if (DebrisEffect)
	{
		DebrisEffect->DestroyComponent();
		DebrisEffect = nullptr;
	}
	if (DiamondDustEffect)
	{
		DiamondDustEffect->DestroyComponent();
		DiamondDustEffect = nullptr;
	}
	for (TObjectPtr<UNiagaraComponent>& Effect : Effects)
	{
		if (Effect)
		{
			Effect->DestroyComponent();
			Effect = nullptr;
		}
	}
	Super::Deinitialize();
}

TArray<UNiagaraComponent*> UDreamWeatherFXSubsystem::GetBolts() const
{
	TArray<UNiagaraComponent*> Alive;
	for (const FBolt& Bolt : Bolts)
	{
		if (UNiagaraComponent* Effect = Bolt.Effect.Get())
		{
			Alive.Add(Effect);
		}
	}
	return Alive;
}

void UDreamWeatherFXSubsystem::HandleLightningStrike(const FDreamLightningStrike& Strike)
{
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	UWorld* World = GetWorld();
	if (!World || !S->bLightningBolts || Strike.Distance > S->BoltMaxDistance || (!World->IsGameWorld() && !S->bPrecipitationInEditor))
	{
		return;
	}
	UNiagaraSystem* System = Cast<UNiagaraSystem>(S->LightningBolt.TryLoad());
	if (!System)
	{
		return;
	}

	// The strike is placed at the view's height: find the ground under it (or keep it where it is).
	FVector End = Strike.Location;
	FHitResult Hit;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(DreamLightningBolt), false);
	if (World->LineTraceSingleByChannel(Hit, End + FVector(0.0, 0.0, S->BoltHeight), End - FVector(0.0, 0.0, S->BoltHeight), ECC_Visibility, Query))
	{
		End = Hit.ImpactPoint;
	}
	// A bolt leaves the cloud a little off to one side of where it lands; its shape comes from the same hash.
	const uint32 Shape = HashCombine(GetTypeHash(++BoltsDrawn), GetTypeHash(Strike.Location));
	const double LeanAngle = double(Shape & 0xffffu) / 65535.0 * UE_DOUBLE_TWO_PI;
	const double Lean = double(S->BoltHeight) * 0.2 * double((Shape >> 16) & 0xffu) / 255.0;
	const FVector Start = End + FVector(FMath::Cos(LeanAngle) * Lean, FMath::Sin(LeanAngle) * Lean, S->BoltHeight);

	// Owned like the precipitation effects (not through the spawn helpers, which refuse to spawn where nothing
	// renders); the subsystem lets it go once its flash is over.
	UObject* Outer = World->GetWorldSettings() ? static_cast<UObject*>(World->GetWorldSettings()) : static_cast<UObject*>(World);
	UNiagaraComponent* Effect = NewObject<UNiagaraComponent>(Outer, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
	Effect->SetAsset(System);
	Effect->SetAutoActivate(false);
	Effect->SetAutoDestroy(false);   // UpdateBolts lets it go (a system that cannot run would otherwise vanish at once)
	Effect->SetUsingAbsoluteLocation(true);
	Effect->SetUsingAbsoluteRotation(true);
	Effect->SetWorldLocation(End);
	Effect->RegisterComponentWithWorld(World);
	Effect->SetVariableVec3(TEXT("User.Start"), Start);
	Effect->SetVariableVec3(TEXT("User.End"), End);
	Effect->SetVariableFloat(TEXT("User.Seed"), float(Shape % 997u));
	Effect->SetVariableFloat(TEXT("User.Glow"), 1.0f);
	// A few pixels wide however far away (about 5 milliradians), never thinner than a real channel's glow.
	Effect->SetVariableFloat(TEXT("User.Width"), FMath::Clamp(Strike.Distance * 0.005f, 60.0f, 5000.0f));
	Effect->Activate(true);
	FBolt& Bolt = Bolts.AddDefaulted_GetRef();
	Bolt.Effect = Effect;
}

void UDreamWeatherFXSubsystem::UpdateBolts(const UDreamWeatherSubsystem& Weather, float DeltaTime)
{
	// A bolt outlives its flash by a moment at most; one that is still around after that is let go.
	constexpr float MaxAge = 4.0f;
	const float Shape = Weather.GetLightningFlashShape();
	for (int32 i = Bolts.Num() - 1; i >= 0; --i)
	{
		FBolt& Bolt = Bolts[i];
		UNiagaraComponent* Effect = Bolt.Effect.Get();
		Bolt.Age += FMath::Max(DeltaTime, 0.0f);
		if (!Effect || Bolt.Age > MaxAge)
		{
			if (Effect)
			{
				Effect->DestroyComponent();
			}
			Bolts.RemoveAt(i);
			continue;
		}
		// The newest bolt is the one flashing; an older one dies away fast.
		Bolt.Glow = i == Bolts.Num() - 1 ? Shape : Bolt.Glow * FMath::Exp(-12.0f * FMath::Max(DeltaTime, 0.0f));
		Effect->SetVariableFloat(TEXT("User.Glow"), Bolt.Glow);
	}
}

UNiagaraComponent* UDreamWeatherFXSubsystem::GetEffect(int32 Layer) const
{
	return Effects.IsValidIndex(Layer) ? Effects[Layer].Get() : nullptr;
}

void UDreamWeatherFXSubsystem::StopPrecipitation()
{
	DebrisRate = 0.0f;
	if (DebrisEffect)
	{
		DebrisEffect->SetVariableFloat(TEXT("User.DebrisRate"), 0.0f);
	}
	DiamondDust = 0.0f;
	if (DiamondDustEffect)
	{
		DiamondDustEffect->SetVariableFloat(TEXT("User.Rate"), 0.0f);
	}
	for (int32 i = 0; i < NumLayers; ++i)
	{
		States[i].DropRate = 0.0f;
		States[i].SplashRate = 0.0f;
		if (UNiagaraComponent* Effect = GetEffect(i))
		{
			Effect->SetVariableFloat(DreamWeatherFX::DropRate, 0.0f);
			Effect->SetVariableFloat(DreamWeatherFX::SplashRate, 0.0f);
		}
	}
}

void UDreamWeatherFXSubsystem::HandleWeatherFrame(UDreamWorldSubsystem& Clock, UDreamWeatherSubsystem& Weather, const FDreamWeatherSample& View, float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DreamWeatherPrecipitation);
	UpdateBolts(Weather, DeltaTime);
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	UWorld* World = GetWorld();
	{
		// The fog's drift: the wind at the view summed (wrapped every 100 km, far beyond any noise's reach in a
		// session), over the wind's own time -- the game's (still while the game is paused, slower in slow motion) by
		// the wind's time scale (still at 0, as the wind is).
		FVector Air = FVector::ZeroVector;
		float WindDelta = DeltaTime;
		if (const UDreamWindSubsystem* WindSubsystem = World ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr)
		{
			Air = WindSubsystem->SampleWindVelocity(Clock.HasFocusLocation() ? Clock.GetFocusLocation() : FVector::ZeroVector);
			WindDelta *= WindSubsystem->GetTimeScale();
		}
		const double Wrap = 1.0e7;
		FogDrift.X = FMath::Fmod(FogDrift.X + Air.X * WindDelta, Wrap);
		FogDrift.Y = FMath::Fmod(FogDrift.Y + Air.Y * WindDelta, Wrap);
		Clock.SetVectorParameter(DreamWeatherFX::Names::MPC_FogDrift, FLinearColor(float(FogDrift.X), float(FogDrift.Y), float(Air.X), float(Air.Y)));
	}
	if (World && World->IsGameWorld() && S->bWindCameraShake)
	{
		// Every local player's camera buffets in a strong wind.
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* Player = It->Get();
			if (Player && Player->IsLocalController() && Player->PlayerCameraManager
				&& !Player->PlayerCameraManager->FindCameraModifierByClass(UDreamWindCameraModifier::StaticClass()))
			{
				UDreamWindCameraModifier::Enable(Player);
			}
		}
	}
	if (!World || !S->bPrecipitation || (!World->IsGameWorld() && !S->bPrecipitationInEditor))
	{
		Weather.NoteWindDebrisDrawn(false);
		StopPrecipitation();
		return;
	}
	if (Effects.Num() != NumLayers)
	{
		Effects.SetNum(NumLayers);
	}

	const FVector ViewLocation = Clock.HasFocusLocation() ? Clock.GetFocusLocation() : FVector::ZeroVector;
	const FVector Forward = Clock.HasViewRotation() ? Clock.GetViewRotation().Vector() : FVector::ForwardVector;
	FVector Wind = FVector::ZeroVector;
	if (const UDreamWindSubsystem* WindSubsystem = World->GetSubsystem<UDreamWindSubsystem>())
	{
		Wind = WindSubsystem->SampleWindVelocity(ViewLocation);
		Wind.Z = 0.0;
	}
	// Only under the clouds: a view over their base has none of it round it.
	const float Under = BelowClouds(float(ViewLocation.Z), GetCloudBase());
	UpdateLayer(RainLayer, S->Rain, FMath::Clamp(View.Rain, 0.0f, 1.0f) * Under, Weather, ViewLocation, Forward, Wind, DeltaTime);
	UpdateLayer(SnowLayer, S->Snow, FMath::Clamp(View.Snow, 0.0f, 1.0f) * Under, Weather, ViewLocation, Forward, Wind, DeltaTime);
	UpdateLayer(HailLayer, S->Hail, FMath::Clamp(View.Hail, 0.0f, 1.0f) * Under, Weather, ViewLocation, Forward, Wind, DeltaTime);
	UpdateLayer(SleetLayer, S->Sleet, FMath::Clamp(View.Sleet, 0.0f, 1.0f) * Under, Weather, ViewLocation, Forward, Wind, DeltaTime);

	// Blown dust, and the debris of a strong wind: both on the dust layer's nearly flat paths, which run while either blows.
	FLinearColor DebrisColor;
	const bool bSouth = Clock.GetCelestialSettings().Latitude < 0.0;
	const float Debris = FMath::SmoothStep(float(S->DebrisWindSpeed.X), float(FMath::Max(S->DebrisWindSpeed.Y, S->DebrisWindSpeed.X + 1.0)), float(Wind.Size2D()))
		* SeasonDebrisAt(SeasonQuarter(Clock), DebrisColor)
		* (Weather.IsWindDebrisSuppressed() ? 0.0f : 1.0f);
	const float Dust = FMath::Clamp(View.Dust, 0.0f, 1.0f);
	const float Blown = FMath::Max(Dust, FMath::Min(Debris, 1.0f)) * Under;
	UpdateLayer(DustLayer, S->Dust, Blown, Weather, ViewLocation, Forward, Wind, DeltaTime, Blown > 0.0f ? Dust / Blown : 0.0f);
	UpdateDebris(Clock, Debris, ViewLocation);
	Weather.NoteWindDebrisDrawn(DebrisRate > 0.0f && DebrisEffect && DebrisEffect->IsActive());
	UpdateDiamondDust(Clock, View, ViewLocation, DeltaTime);
	UpdateFogScattering(FMath::Clamp(View.Fog, 0.0f, 1.0f));
}

float UDreamWeatherFXSubsystem::FogScattering(float Fog, float Clear, float Full)
{
	// (A little fog -- rain's haze -- hardly; a fog bank all of it.)
	return FMath::Lerp(Clear, FMath::Max(Full, Clear), FMath::SmoothStep(0.15f, 0.7f, Fog));
}

void UDreamWeatherFXSubsystem::UpdateFogScattering(float Fog)
{
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	const UWorld* World = GetWorld();
	const UDreamSkySubsystem* SkySubsystem = World ? World->GetSubsystem<UDreamSkySubsystem>() : nullptr;
	ADreamSky* Sky = SkySubsystem ? SkySubsystem->GetSky() : nullptr;
	UExponentialHeightFogComponent* HeightFog = Sky ? Sky->HeightFog.Get() : nullptr;
	const UExponentialHeightFogComponent* DefaultFog = GetDefault<ADreamSky>()->HeightFog.Get();
	if (!HeightFog || !DefaultFog || S->FogForwardScattering <= 0.0f)
	{
		return;
	}
	const float Wanted = FogScattering(Fog, DefaultFog->VolumetricFogScatteringDistribution, S->FogForwardScattering);
	if (!FMath::IsNearlyEqual(HeightFog->VolumetricFogScatteringDistribution, Wanted, 0.005f))
	{
		HeightFog->SetVolumetricFogScatteringDistribution(Wanted);
	}
}

UNiagaraComponent* UDreamWeatherFXSubsystem::EnsureEffect(int32 Index, const FDreamPrecipitationLayer& Layer, const FVector& ViewLocation)
{
	if (UNiagaraComponent* Existing = GetEffect(Index))
	{
		return Existing;
	}
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Layer.System.TryLoad());
	UWorld* World = GetWorld();
	if (!System || !World)
	{
		return nullptr;
	}
	// Owned by the world settings actor, like any effect spawned at a location; never saved with the level.
	UObject* Outer = World->GetWorldSettings() ? static_cast<UObject*>(World->GetWorldSettings()) : static_cast<UObject*>(World);
	UNiagaraComponent* Effect = NewObject<UNiagaraComponent>(Outer, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
	Effect->SetAsset(System);
	Effect->SetAutoActivate(false);
	Effect->SetAutoDestroy(false);
	Effect->SetUsingAbsoluteLocation(true);
	Effect->SetUsingAbsoluteRotation(true);
	Effect->SetWorldLocation(ViewLocation);
	Effect->RegisterComponentWithWorld(World);
	Effects[Index] = Effect;
	States[Index].bActivated = false;
	return Effect;
}

void UDreamWeatherFXSubsystem::UpdateLayer(int32 Index, const FDreamPrecipitationLayer& Layer, float Strength, UDreamWeatherSubsystem& Weather,
	const FVector& ViewLocation, const FVector& Forward, const FVector& Wind, float DeltaTime, float DropShare)
{
	using namespace DreamWeatherFX;
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	FLayerState& State = States[Index];
	UNiagaraComponent* Effect = GetEffect(Index);
	const bool bFalling = Strength > 0.001f && (Layer.DropsPerSecond > 0.0f || Layer.SplashesPerSecond > 0.0f);

	// The dust still in the air: the dust's own share of the blowing (the debris on its paths is not dust), its square
	// root (fewer motes spawn as well, so the haze thins about as the weather does).
	const float PresenceTarget = bFalling ? FMath::Sqrt(FMath::Clamp(Strength * DropShare, 0.0f, 1.0f)) : 0.0f;
	const float WasPresent = State.Presence;
	State.Presence = FMath::FInterpConstantTo(State.Presence, PresenceTarget, FMath::Max(DeltaTime, 0.0f), PresenceRate);
	if (Effect && Index == DustLayer)
	{
		Effect->SetVariableFloat(Presence, State.Presence);
		// Faded out: what is still flying is invisible now (its alpha follows Presence); it goes at once rather than be
		// simulated for the rest of its 20 s.
		if (State.Presence <= 0.0f && WasPresent > 0.0f && State.bActivated)
		{
			Effect->DeactivateImmediate();
			State.bActivated = false;
		}
	}

	if (!bFalling)
	{
		State.DropRate = 0.0f;
		State.SplashRate = 0.0f;
		if (Effect)
		{
			Effect->SetVariableFloat(DropRate, 0.0f);
			Effect->SetVariableFloat(SplashRate, 0.0f);
			State.Idle += FMath::Max(DeltaTime, 0.0f);
			if (State.Idle > IdleSecondsBeforeDeactivate && State.bActivated)
			{
				Effect->Deactivate();
				State.bActivated = false;
			}
		}
		return;
	}
	State.Idle = 0.0f;

	// Downwind, but never flatter than MaxSlant: a gale would otherwise send snow sideways for hundreds of metres.
	FVector Drift = Wind * double(Layer.WindDrift);
	const double MaxSideways = double(Layer.MaxSlant) * double(Layer.FallSpeed);
	if (Drift.SizeSquared2D() > FMath::Square(MaxSideways))
	{
		Drift = Drift.GetSafeNormal2D() * MaxSideways;
	}
	State.FallVelocity = FVector(Drift.X, Drift.Y, -double(Layer.FallSpeed));
	FDreamWeatherFallPaths::FParams Params;
	Params.Capacity = S->PathCount;
	Params.RefreshSeconds = S->PathRefreshSeconds;
	Params.Radius = S->PathRadius;
	Params.ForwardBias = S->PathForwardBias;
	Params.StartHeight = S->PathStartHeight;
	Params.MaxLength = S->PathMaxLength;
	Params.Channel = S->PathChannel;
	if (Index == DustLayer)
	{
		// Blown along the ground: short, low paths (a dust path starts some 70 m upwind, a few metres up).
		Params.StartHeight = FMath::Min(Params.StartHeight, 600.0f);
		Params.MaxLength = FMath::Min(Params.MaxLength, 1200.0f);
	}
	auto Covered = [&Weather](const FVector& P) { return 1.0f - Weather.GetExposureAt(P); };

	// Each path slanted by the wind where it comes down (the CPU's: the terrain map's wind shadow stands the rain up
	// behind a wall); the wind fluid's eddies and blasts come on top per particle (DreamWindDeviation in the effects).
	UWorld* World = GetWorld();
	const UDreamWindSubsystem* WindField = World ? World->GetSubsystem<UDreamWindSubsystem>() : nullptr;
	auto FallVelocityAt = [&](const FVector& P)
	{
		FVector Air = WindField ? WindField->SampleWindVelocity(P) : Wind;
		FVector Slant = FVector(Air.X, Air.Y, 0.0) * double(Layer.WindDrift);
		if (Slant.SizeSquared2D() > FMath::Square(MaxSideways))
		{
			Slant = Slant.GetSafeNormal2D() * MaxSideways;
		}
		return FVector(Slant.X, Slant.Y, -double(Layer.FallSpeed));
	};

	// A view that jumped far (a teleport, a cut) gets a whole new buffer at once; otherwise the buffer turns over
	// every PathRefreshSeconds and follows a walking view.
	if (State.Paths.GetEnds().Num() != Params.Capacity || FVector::DistSquared2D(ViewLocation, State.PathOrigin) > FMath::Square(double(Params.Radius)))
	{
		State.Paths.Fill(World, ViewLocation, Forward, FallVelocityAt, Params, Covered);
		State.PathOrigin = ViewLocation;
		// A jump: what is falling round where the view was goes at once (the fill below puts the air round the new place
		// full; with the old drops still alive the emitter would run past its room).
		if (Effect && State.bActivated)
		{
			Effect->ResetSystem();
		}
		State.SinceUpload = S->UploadInterval;
		State.bFillPending = true;
	}
	else
	{
		State.Paths.Update(World, ViewLocation, Forward, FallVelocityAt, DeltaTime, Params, Covered);
		State.PathOrigin = FMath::Lerp(State.PathOrigin, ViewLocation, double(FMath::Clamp(DeltaTime / FMath::Max(Params.RefreshSeconds, 0.05f), 0.0f, 1.0f)));
	}

	const int32 Count = State.Paths.GetEnds().Num();
	const float Landed = Count > 0 ? float(State.Paths.CountLanded()) / float(Count) : 0.0f;
	// (As many as the quality's particle density allows.)
	const float Density = FMath::Max(DreamWeatherFX::CVarParticleDensity.GetValueOnGameThread(), 0.0f);
	// (And no more than the emitter has room for: a long fall -- a high view, a slow snow -- thins the fall instead.)
	double FallSeconds = 0.0;
	for (const FVector4& End : State.Paths.GetEnds())
	{
		FallSeconds += End.W;
	}
	const float MeanFall = Count > 0 ? float(FallSeconds / double(Count)) : 0.0f;
	State.DropRate = BudgetedRate(Layer.DropsPerSecond * Strength * FMath::Clamp(DropShare, 0.0f, 1.0f) * Density, MeanFall, Layer.Lifetime, Layer.MaxParticles);
	State.SplashRate = Layer.SplashesPerSecond * Strength * Landed * Density;

	Effect = EnsureEffect(Index, Layer, ViewLocation);
	if (!Effect)
	{
		return;
	}
	// The effect rides along with the view (its bounds are around it); the particles live in world space.
	if (!Effect->GetComponentLocation().Equals(ViewLocation, 1.0))
	{
		Effect->SetWorldLocation(ViewLocation);
	}
	State.SinceUpload += FMath::Max(DeltaTime, 0.0f);
	if (State.Paths.GetGeneration() != State.UploadedGeneration && State.SinceUpload >= S->UploadInterval)
	{
		UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector4(Effect, Paths, State.Paths.GetEnds());
		UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector(Effect, Starts, State.Paths.GetStarts());
		UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector(Effect, Normals, State.Paths.GetNormals());
		State.UploadedGeneration = State.Paths.GetGeneration();
		State.SinceUpload = 0.0f;
	}
	// Once: an effect whose system is still compiling reports itself inactive until it can run, and asking
	// again every frame would restart it every frame.
	if (!State.bActivated)
	{
		State.bActivated = true;
		State.bFillPending = true;
		Effect->Activate(true);
		UE_LOG(LogDreamWeatherFX, Display, TEXT("%s starts: %d paths (%.0f%% landed), %.0f drops/s, %.0f splashes/s, falling (%.0f, %.0f, %.0f) cm/s"),
			DreamWeatherFX::LayerName(Index), Count, Landed * 100.0f, State.DropRate, State.SplashRate,
			State.FallVelocity.X, State.FallVelocity.Y, State.FallVelocity.Z);
	}

	// Fill the air at once when the effect starts or the view jumps: one frame spawns the drops steady rain keeps
	// in the air, each somewhere along its path. Without it, snow (some twenty seconds to come down) would take
	// that long to reach the view. After that frame, drops start at the top of their paths.
	float SpawnRate = State.DropRate;
	float SpawnAnywhere = 0.0f;
	if (State.bFillPending && Effect->IsActive() && DeltaTime > 0.0f && Count > 0)
	{
		State.bFillPending = false;
		// (Those that live through their fall; within the room the steady rate leaves.)
		const float InTheAir = FMath::Min(State.DropRate * FMath::Min(MeanFall, Layer.Lifetime),
			FMath::Max(float(Layer.MaxParticles) - State.DropRate * DeltaTime, 0.0f));
		SpawnRate += InTheAir / DeltaTime;
		SpawnAnywhere = InTheAir / FMath::Max(InTheAir + State.DropRate * DeltaTime, 1.0f);
		State.FillCount = InTheAir;
		UE_LOG(LogDreamWeatherFX, Display, TEXT("%s fills the air: %.0f drops (%.1f s average fall)"),
			DreamWeatherFX::LayerName(Index), InTheAir, MeanFall);
	}
	Effect->SetVariableFloat(DropRate, SpawnRate);
	Effect->SetVariableFloat(SplashRate, State.SplashRate);
	Effect->SetVariableFloat(TEXT("User.WindResponse"), FMath::Max(Layer.WindResponse, 0.0f));
	Effect->SetVariableFloat(Anywhere, SpawnAnywhere);
	DreamWeatherFX::SetLookParameters(*Effect, Index, *S);
	if (Index == DustLayer)
	{
		Effect->SetVariableFloat(Presence, State.Presence);
	}
}

float UDreamWeatherFXSubsystem::SeasonDebris(const FDateTime& Date, bool bSouthernHemisphere, FLinearColor& OutColor)
{
	// Quarters of the year from 1 March.
	const int32 Year = Date.GetMonth() >= 3 ? Date.GetYear() : Date.GetYear() - 1;
	const FDateTime March(Year, 3, 1);
	const double Quarter = (Date - March).GetTotalDays() / (FDateTime(Year + 1, 3, 1) - March).GetTotalDays() * 4.0 + (bSouthernHemisphere ? 2.0 : 0.0);
	return SeasonDebrisAt(Quarter, OutColor);
}

double UDreamWeatherFXSubsystem::SeasonQuarter(const UDreamWorldSubsystem& Clock)
{
	if (Clock.HasSeasonOverride())
	{
		return double(Clock.GetSeason()) + 0.5;
	}
	const FDateTime Date = Clock.GetDateTime();
	const int32 Year = Date.GetMonth() >= 3 ? Date.GetYear() : Date.GetYear() - 1;
	const FDateTime March(Year, 3, 1);
	return (Date - March).GetTotalDays() / (FDateTime(Year + 1, 3, 1) - March).GetTotalDays() * 4.0 + (Clock.GetCelestialSettings().Latitude < 0.0 ? 2.0 : 0.0);
}

float UDreamWeatherFXSubsystem::SeasonDebrisAt(double Quarter, FLinearColor& OutColor)
{
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	// Each season whole in its middle month, blending over the month at a turn.
	const float Amount[4] = { S->DebrisSeasonAmount.X, S->DebrisSeasonAmount.Y, S->DebrisSeasonAmount.Z, S->DebrisSeasonAmount.W };
	const FLinearColor Colors[4] = { S->DebrisSpring, S->DebrisSummer, S->DebrisAutumn, S->DebrisWinter };
	float Weights[4];
	float Sum = 0.0f;
	for (int32 i = 0; i < 4; ++i)
	{
		double Q = FMath::Fmod(Quarter - double(i) + 8.0, 4.0);
		Q = Q > 2.0 ? Q - 4.0 : Q;
		Weights[i] = float(FMath::Clamp((FMath::Min(Q, 1.0 - Q) + 1.0 / 6.0) * 3.0, 0.0, 1.0));
		Sum += Weights[i];
	}
	float Out = 0.0f;
	OutColor = FLinearColor::Black;
	for (int32 i = 0; i < 4; ++i)
	{
		const float W = Sum > 0.0f ? Weights[i] / Sum : 0.25f;
		Out += Amount[i] * W;
		OutColor += Colors[i] * W;
	}
	return FMath::Max(Out, 0.0f);
}

void UDreamWeatherFXSubsystem::UpdateDebris(UDreamWorldSubsystem& Clock, float Strength, const FVector& ViewLocation)
{
	using namespace DreamWeatherFX;
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	const FLayerState& Blown = States[DustLayer];
	DebrisRate = S->DebrisPerSecond * FMath::Max(Strength, 0.0f) * FMath::Max(DreamWeatherFX::CVarParticleDensity.GetValueOnGameThread(), 0.0f);
	if (DebrisRate <= 0.0f && !DebrisEffect)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!DebrisEffect && World)
	{
		UNiagaraSystem* System = Cast<UNiagaraSystem>(S->WindDebris.TryLoad());
		if (!System)
		{
			return;
		}
		UObject* Outer = World->GetWorldSettings() ? static_cast<UObject*>(World->GetWorldSettings()) : static_cast<UObject*>(World);
		DebrisEffect = NewObject<UNiagaraComponent>(Outer, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
		DebrisEffect->SetAsset(System);
		DebrisEffect->SetAutoActivate(false);
		DebrisEffect->SetAutoDestroy(false);
		DebrisEffect->SetUsingAbsoluteLocation(true);
		DebrisEffect->SetUsingAbsoluteRotation(true);
		DebrisEffect->SetWorldLocation(ViewLocation);
		DebrisEffect->RegisterComponentWithWorld(World);
		// Around the view only: the demo spawn box is off.
		DebrisEffect->SetVariableFloat(TEXT("User.SpawnRate"), 0.0f);
		DebrisUploaded = 0;
	}
	if (!DebrisEffect)
	{
		return;
	}
	if (!DebrisEffect->GetComponentLocation().Equals(ViewLocation, 1.0))
	{
		DebrisEffect->SetWorldLocation(ViewLocation);
	}
	if (Blown.Paths.GetGeneration() != DebrisUploaded && Blown.Paths.GetEnds().Num() > 0)
	{
		UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector4(DebrisEffect, Paths, Blown.Paths.GetEnds());
		UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector(DebrisEffect, Starts, Blown.Paths.GetStarts());
		UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector(DebrisEffect, Normals, Blown.Paths.GetNormals());
		DebrisUploaded = Blown.Paths.GetGeneration();
	}
	FLinearColor Color;
	SeasonDebrisAt(SeasonQuarter(Clock), Color);
	DebrisEffect->SetVariableFloat(TEXT("User.DebrisRate"), DebrisRate);
	DebrisEffect->SetVariableLinearColor(TEXT("User.DebrisColor"), Color);
	if (DebrisRate > 0.0f && !DebrisEffect->IsActive())
	{
		DebrisEffect->Activate(true);
	}
}

float UDreamWeatherFXSubsystem::DiamondDustAmount(float Temperature, float CloudCoverage, float Precipitation, float SunZ, float Outside)
{
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	// Colder than the first temperature they start, by the second they are at their most.
	const float Warm = float(S->DiamondDustTemperature.X);
	const float Cold = float(FMath::Min(S->DiamondDustTemperature.Y, S->DiamondDustTemperature.X - 0.1));
	const float Frost = FMath::Clamp((Warm - Temperature) / (Warm - Cold), 0.0f, 1.0f);
	// A clear sky (a little cloud thins them), nothing falling, the sun up some degrees, the open air.
	const float MaxCloud = FMath::Max(S->DiamondDustMaxCloud, 0.01f);
	const float Clear = 1.0f - FMath::SmoothStep(MaxCloud * 0.5f, MaxCloud, CloudCoverage);
	const float Dry = 1.0f - FMath::SmoothStep(0.02f, 0.1f, Precipitation);
	const float Sun = FMath::SmoothStep(0.0f, 0.06f, SunZ);
	return FMath::SmoothStep(0.0f, 1.0f, Frost) * Clear * Dry * Sun * FMath::Clamp(Outside, 0.0f, 1.0f);
}

void UDreamWeatherFXSubsystem::UpdateDiamondDust(UDreamWorldSubsystem& Clock, const FDreamWeatherSample& View, const FVector& ViewLocation, float DeltaTime)
{
	const UDreamWeatherFXSettings* S = UDreamWeatherFXSettings::Get();
	const FDreamCelestialState& Sky = Clock.GetCelestial();
	// Indoors or under a roof none: the rooms that keep the weather out, and how open the view is to the sky.
	const float Outside = FMath::Min(1.0f - Clock.GetInteriorAt(ViewLocation, true), FMath::SmoothStep(0.3f, 0.8f, View.Exposure));
	DiamondDust = DiamondDustAmount(View.Temperature, View.CloudCoverage, View.Precipitation, float(Sky.SunDirection.Z), Outside);
	// What is flying fades with the air: within some three seconds (a step indoors, a cloud over the sun).
	DiamondDustShown = FMath::FInterpConstantTo(DiamondDustShown, DiamondDust, FMath::Max(DeltaTime, 0.0f), 0.35f);
	const float Rate = S->DiamondDustPerSecond * DiamondDust * FMath::Max(DreamWeatherFX::CVarParticleDensity.GetValueOnGameThread(), 0.0f);
	if (DiamondDustShown <= 0.0f && !DiamondDustEffect)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!DiamondDustEffect && World)
	{
		UNiagaraSystem* System = Cast<UNiagaraSystem>(S->DiamondDust.TryLoad());
		if (!System)
		{
			return;
		}
		// Owned like the precipitation's effects, never saved with the level.
		UObject* Outer = World->GetWorldSettings() ? static_cast<UObject*>(World->GetWorldSettings()) : static_cast<UObject*>(World);
		DiamondDustEffect = NewObject<UNiagaraComponent>(Outer, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
		DiamondDustEffect->SetAsset(System);
		DiamondDustEffect->SetAutoActivate(false);
		DiamondDustEffect->SetAutoDestroy(false);
		DiamondDustEffect->SetUsingAbsoluteLocation(true);
		DiamondDustEffect->SetUsingAbsoluteRotation(true);
		DiamondDustEffect->SetWorldLocation(ViewLocation);
		DiamondDustEffect->RegisterComponentWithWorld(World);
		DiamondDustIdle = 0.0f;
	}
	if (!DiamondDustEffect)
	{
		return;
	}
	if (!DiamondDustEffect->GetComponentLocation().Equals(ViewLocation, 1.0))
	{
		DiamondDustEffect->SetWorldLocation(ViewLocation);
	}
	DiamondDustEffect->SetVariableFloat(TEXT("User.Rate"), Rate);
	DiamondDustEffect->SetVariableFloat(TEXT("User.Intensity"), DiamondDustShown);
	DiamondDustEffect->SetVariableVec3(TEXT("User.SunDir"), Sky.SunDirection.GetSafeNormal());
	if (Rate > 0.0f)
	{
		DiamondDustIdle = 0.0f;
		if (!DiamondDustEffect->IsActive())
		{
			DiamondDustEffect->Activate(true);
		}
	}
	else if (DiamondDustEffect->IsActive())
	{
		// Faded out: what is still flying goes at once rather than be simulated for the rest of its life.
		DiamondDustIdle += FMath::Max(DeltaTime, 0.0f);
		if (DiamondDustShown <= 0.0f || DiamondDustIdle > DreamWeatherFX::IdleSecondsBeforeDeactivate)
		{
			DiamondDustEffect->DeactivateImmediate();
		}
	}
}
