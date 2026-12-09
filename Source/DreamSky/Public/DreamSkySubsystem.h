// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DreamSkyTypes.h"
#include "DreamSkyStyle.h"
#include "DreamSkyWhy.h"
#include "DreamWorldSharedTargets.h"
#include "DreamSkySubsystem.generated.h"

class ADreamSky;
class UPostProcessComponent;
class UTexture;
class UTexture2D;
class UTextureRenderTarget2D;
class UDreamSkyModifier;
class ADreamSkyMomentVolume;
class UDreamSkyStyle;
class UDreamWorldSubsystem;
class FDreamSkyCloudViewExtension;
struct FDreamWorldSnapshot;

/** Who put a sky modifier in the stack. */
UENUM(BlueprintType)
enum class EDreamSkyModifierSource : uint8
{
	/** AddModifier, RemoveModifier, SetModifierAlpha (kept in snapshots). */
	Script,
	/** The weather in effect at the view (UDreamWeatherPreset::SkyModifier), at its weight there. */
	Weather,
	/** The sky actor, by a condition. */
	Condition,
	/** A volume the view is in, by how far in it is. */
	Region,
	/** A sequence playing, by its section's weight. */
	Sequence,
};

/** Where a sky modifier in the stack stands in its fade (FDreamSkyModifierView). */
UENUM(BlueprintType)
enum class EDreamSkyModifierFade : uint8
{
	/** On its way in. */
	FadingIn,
	/** In as far as it goes. */
	In,
	/** On its way out, to leave the stack. */
	FadingOut,
	/** Held where something sets it, each update or by SetModifierAlpha: not faded in or out by itself. */
	Driven,
};

/** A sky modifier in the stack as it stands, to be shown (UDreamSkySubsystem::GetModifierStack). */
USTRUCT(BlueprintType)
struct DREAMSKY_API FDreamSkyModifierView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Dream Sky|Modifiers")
	TObjectPtr<UDreamSkyModifier> Modifier;

	UPROPERTY(BlueprintReadOnly, Category = "Dream Sky|Modifiers")
	EDreamSkyModifierSource Source = EDreamSkyModifierSource::Script;

	/** The modifier's priority (higher goes on later). */
	UPROPERTY(BlueprintReadOnly, Category = "Dream Sky|Modifiers")
	int32 Priority = 0;

	/** How much it takes effect now, 0..1. */
	UPROPERTY(BlueprintReadOnly, Category = "Dream Sky|Modifiers")
	float Alpha = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Dream Sky|Modifiers")
	EDreamSkyModifierFade Fade = EDreamSkyModifierFade::FadingIn;

	/** Seconds it stays in full before it fades out by itself (0: until removed), and those it has stayed so far. */
	UPROPERTY(BlueprintReadOnly, Category = "Dream Sky|Modifiers")
	float HoldFor = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Dream Sky|Modifiers")
	float Held = 0.0f;
};

/** Where a sky modifier a script added stands in its run (UDreamSkySubsystem::OnMoment). */
UENUM(BlueprintType)
enum class EDreamSkyMomentPhase : uint8
{
	/** It has faded in, in full. */
	FadedIn,
	/** It has begun to fade out: removed, or its HoldSeconds over. */
	FadingOut,
	/** It has faded out and left the stack. */
	Ended,
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnDreamSkyMoment, UDreamSkyModifier*, Modifier, EDreamSkyMomentPhase, Phase);

/** A sky modifier in the stack (UDreamSkySubsystem::AddModifier and the rest). */
USTRUCT()
struct DREAMSKY_API FDreamSkyActiveModifier
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UDreamSkyModifier> Modifier;

	/** How far along its fade it is, 0..1 (its alpha before the fade's shape and MaxAlpha). */
	float Progress = 0.0f;
	/** Where Progress is heading. */
	float Target = 1.0f;
	/** How fast it heads there, per second (0: it is there at once). */
	float Rate = 0.0f;
	/** Dropped once faded out. */
	bool bRemoving = false;
	/** Driven by SetModifierAlpha: Progress is its alpha as it stands (no fade shape). */
	bool bManual = false;
	/** Who put it in the stack. One not of Script is held anew every update (SetDrivenModifier) or dropped. */
	EDreamSkyModifierSource Source = EDreamSkyModifierSource::Script;
	/** The update it was last held in. */
	uint32 DrivenSerial = 0;
	/** Order it was added in (among modifiers of one priority, the later goes on later). */
	uint32 Order = 0;
	/** Added to the modifier's priority for this entry (a sequence's over the game's own). */
	int32 PriorityBoost = 0;
	/** Seconds it stays in full before it fades out by itself (0: until removed), and those it has stayed so far. */
	float HoldFor = 0.0f;
	float Held = 0.0f;
	/** OnMoment has told of it fading in, and of it fading out. */
	bool bToldIn = false;
	bool bToldOut = false;

	/** Its post process, while it has one. */
	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> PostProcess;

	/** How much it takes effect now, 0..1. */
	float GetAlpha() const;
	/** Its place in the order the stack goes on in: the modifier's priority, plus the entry's boost. */
	int32 GetPriority() const;
};

/** A sky modifier in the stack as a snapshot keeps it. */
USTRUCT()
struct DREAMSKY_API FDreamSkyModifierState
{
	GENERATED_BODY()

	UPROPERTY()
	FSoftObjectPath Modifier;
	UPROPERTY()
	float Progress = 0.0f;
	UPROPERTY()
	float Target = 1.0f;
	UPROPERTY()
	float Rate = 0.0f;
	UPROPERTY()
	bool bRemoving = false;
	UPROPERTY()
	bool bManual = false;
	UPROPERTY()
	int32 Order = 0;
	UPROPERTY()
	float HoldFor = 0.0f;
	UPROPERTY()
	float Held = 0.0f;
	UPROPERTY()
	bool bToldIn = false;
	UPROPERTY()
	bool bToldOut = false;
};

/** What the sky keeps in a world snapshot (FDreamWorldSnapshot::Extensions): the modifiers, the scripted part of it. */
USTRUCT()
struct DREAMSKY_API FDreamSkySnapshotData
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FDreamSkyModifierState> Modifiers;
	UPROPERTY()
	int32 NextOrder = 0;
};

/**
 * The lighting director of a world's sky.
 *
 * Runs inside the world clock's tick (UDreamWorldSubsystem::OnWorldTick), right after the sun and moon moved:
 * the active ADreamSky's style turns the celestial state into lighting, which is eased while the clock runs
 * (so a toon ramp never flickers across its threshold) and snapped when the clock jumps; the sky actor's
 * lights, sky light, fog and exposure follow; and the look of the dome plus the lighting are written to the
 * shared parameter collection, where the sky material and any other material read them.
 */
UCLASS()
class DREAMSKY_API UDreamSkySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Dream Sky", meta = (WorldContext = "WorldContextObject", DisplayName = "Get Dream Sky"))
	static UDreamSkySubsystem* Get(const UObject* WorldContextObject);

	/** The plugin's default style. */
	static UDreamSkyStyle* GetDefaultStyle();

	//~ USubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void RegisterSky(ADreamSky* Sky);
	void UnregisterSky(ADreamSky* Sky);

	/** The sky actor in charge (the first registered that is still alive), or null. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	ADreamSky* GetSky() const;

	/** The lighting as applied this frame: main light, ambient, fog, exposure, day phase. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	const FDreamSkyLighting& GetLighting() const { return Applied; }

	/** The dome's look this frame. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	const FDreamSkyLook& GetLook() const { return Look; }

	/**
	 * How bright the light shafts below the clouds are drawn now (FDreamSkyLightShafts): the look's (style and modifiers)
	 * as the cloud cover breaks the sun into them, gone with the main light under the horizon. 0: none drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetLightShaftStrength() const;

	/**
	 * How wet the camera's lens is, 0..1: gathering while the view is out in the rain facing into it, drying off under
	 * a roof, indoors or once it stops (the style's ScreenDroplets; at once in cinematic updates and on clock jumps).
	 * Kept whether or not the drops are drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetScreenWetness() const { return ScreenWetness; }

	/**
	 * How frosted the camera's lens is, 0..1 of the way in from its rim: growing while the view is out in the snow in
	 * the cold, fading slowly out in the cold once it is over, melting indoors or in the warm (the style's ScreenFrost;
	 * at once in cinematic updates and on clock jumps). Kept whether or not the frost is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetScreenFrost() const { return ScreenFrost; }

	/**
	 * How much of the sun reaches the camera's lens past what stands round the view, 0..1: traces from the view toward
	 * the sun over the style's LensLeak.ShadeDistance (the sun's disk and a little round it), eased over its ShadeSeconds
	 * (at once in cinematic updates and on clock jumps); 0 with the sun under the horizon. The clouds are not in it (the
	 * lens leak reads their transmittance on the GPU). Traced while the lens leak or the lens dirt is drawn, else 1.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetLensSunReach() const { return LensSunReach; }

	/**
	 * How misted the camera's lens is, 0..1: carried from the cold into warm air, the cold lens fogs up, and clears as it
	 * takes the air's temperature (the style's LensFog; none while the weather is not running; at once clear in cinematic
	 * updates and on clock jumps). Kept whether or not the mist is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetLensFog() const { return LensFog; }

	/** The camera's lens's own temperature (degrees C), following the air round it over the style's LensFog.WarmSeconds. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetLensTemperature() const { return LensTemperature; }

	/**
	 * How strongly hot air shimmers near the horizon, 0..1: the hotter (the style's HeatHaze), the higher the sun, the
	 * clearer and drier the air, the stiller the wind. Kept whether or not the shimmer is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetHeatHaze() const { return HeatHaze; }

	/**
	 * How strongly far hot ground shows a road mirage, 0..1: as hot (the style's HeatHaze), the sun as high, the air as
	 * clear and dry as for the shimmer, the wind or not. Kept whether or not it is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetMirage() const { return Mirage; }

	/**
	 * How strongly a rainbow shows, 0..1: rain in the air (as it falls, and the style's Rainbow.LingerSeconds after)
	 * or fog (a fogbow), the main light low (below 42 degrees) and not behind the clouds. Kept whether or not it is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetRainbow() const { return Rainbow; }

	/**
	 * How fine the drops showing the bow are, 0 rain (a rainbow) .. 1 fog (a broad white fogbow); a drizzle's in
	 * between (the style's Rainbow.DrizzleBelow).
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetRainbowFineness() const { return RainbowFineness; }

	/**
	 * How strongly a glory can show round the point away from the main light, 0..1: on the fog (the style's Glory.FogFrom
	 * to FogFull) the light reaches, or on the clouds below once the view is over their base. Where it shows is the
	 * view's: only where it looks down on the fog or the clouds. Kept whether or not it is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetGlory() const { return FMath::Max(GloryInFog, GloryOnClouds); }

	/**
	 * How strongly the sun pillar shows, 0..1: the main light low (the style's SunPillar.LowFrom) and ice in the air --
	 * a sheet of high cloud, or the cold with fog, snow or diamond dust. Kept whether or not it is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetSunPillar() const { return SunPillar; }

	/**
	 * How far into a green flash the sun is, 0..1: over a sea horizon (the sky's bSeaHorizon) in clean air, the last
	 * second or so (the style's GreenFlash.Seconds, of the world) before its upper edge goes under, or the first after it
	 * shows. Kept whether or not it is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetGreenFlash() const { return GreenFlash; }

	/** Of the glory's, the fog's share and the clouds'. */
	float GetGloryInFog() const { return GloryInFog; }
	float GetGloryOnClouds() const { return GloryOnClouds; }

	/**
	 * How the sky directs one effect now: the style's tier for it (UDreamSkyStyle::Directed), the sky modifiers in effect
	 * taking it their share of the way to theirs.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	FDreamSkyDirecting GetDirected(EDreamSkyDirected Effect) const
	{
		return Effect < EDreamSkyDirected::Num ? Directed[int32(Effect)] : FDreamSkyDirecting();
	}

	/** How one layer of the sky is drawn now: the style's look for it (UDreamSkyStyle::Looks), or the last sky modifier's
	 *  in effect that sets it and is at least half way in. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	EDreamSkyLayerLook GetLayerLook(EDreamSkyLayer Layer) const
	{
		return Layer < EDreamSkyLayer::Num ? LayerLooks[int32(Layer)] : EDreamSkyLayerLook::AsStyle;
	}

	/** The sky modifier whose look a layer is drawn in now (GetLayerLook); none while it is the style's. */
	FName GetLayerLookMoment(EDreamSkyLayer Layer) const
	{
		return Layer < EDreamSkyLayer::Num ? LayerLookMoments[int32(Layer)] : NAME_None;
	}

	/** The look one layer is drawn in now (GetLayerLook against the sky's look); unset as the style has it. */
	TOptional<EDreamSkyCloudLook> ResolveLayerLook(EDreamSkyLayer Layer) const
	{
		return FDreamSkyLayerLooks::Resolve(GetLayerLook(Layer), SkyLook);
	}

	/** The look a layer is dissolving from (a sky modifier's LookDissolveSeconds): drawn where the dissolve has not
	 *  reached yet (GetLayerLookMix). The layer's look itself (GetLayerLook) while it is not dissolving. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	EDreamSkyLayerLook GetLayerLookFrom(EDreamSkyLayer Layer) const
	{
		return Layer < EDreamSkyLayer::Num ? LayerLooksFrom[int32(Layer)] : EDreamSkyLayerLook::AsStyle;
	}

	/** How far the layers' looks have dissolved from their old looks into the new (0..1): the share of the pixels drawn
	 *  in the new. 1 while none is dissolving. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetLayerLookMix() const { return LookMix; }

	/** GetLayerLookFrom against the sky's look; unset as the style has it. */
	TOptional<EDreamSkyCloudLook> ResolveLayerLookFrom(EDreamSkyLayer Layer) const
	{
		return FDreamSkyLayerLooks::Resolve(GetLayerLookFrom(Layer), SkyLook);
	}

	/**
	 * Why a directed effect shows as much as it does now: the shares this update let it through by, as it reckoned them
	 * (not known before the sky's first update, nor for an effect no update has reached).
	 */
	const FDreamSkyWhy& GetWhy(EDreamSkyDirected Effect) const
	{
		static const FDreamSkyWhy None;
		return Effect < EDreamSkyDirected::Num ? Why[int32(Effect)] : None;
	}

	/**
	 * Shows an effect for a preview while it is on: its conditions and its hours not asked, and where the world would
	 * put it out of sight (its place not directed) placed as its Artistic tier places it -- its size and brightness as
	 * they are. Nothing of it is saved; ClearPreviews ends them all.
	 */
	void SetPreview(EDreamSkyDirected Effect, bool bOn);
	bool IsPreviewing(EDreamSkyDirected Effect) const { return Effect < EDreamSkyDirected::Num && (Previews & (1u << uint32(Effect))) != 0; }
	void ClearPreviews() { Previews = 0; }

	/** Of the rainbow's: the light's share (low, out of the clouds) and the rain's (or the fog's) in the air at the view. */
	float GetRainbowLight() const { return RainbowLight; }
	float GetRainbowRainHere() const { return RainbowRainHere; }

	/**
	 * How strongly the day brings one of the rarer optics (the style's OpticsDays, for the world's seed and the date):
	 * 0 not today, 1 in full (always 1 with the draw off).
	 */
	float GetOpticsToday(FDreamSkyOpticsDays::EWhich Which) const { return OpticsToday[int32(Which)]; }

	/**
	 * How much of the Milky Way shows, 0..1 of the darkest night's: the night's darkness, the moon's light, a city's,
	 * the haze, fog and cloud. Kept whether or not it is drawn.
	 */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetMilkyWayVisibility() const { return MilkyWayVisibility; }
	/** How much of the night sky the weather lets through now (UDreamSkyStyle::NightSkyThrough), 0..1. */
	float GetNightSkyThrough() const { return NightSkyThroughShare; }

	/** The meteor shower active on the world's date (the style's showers; none in the gaps), its rate and radiant. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	FDreamSkyShowerActivity GetMeteorShower() const { return MeteorShower; }

	/** Meteors an hour over the whole sky as drawn now (sporadic and the shower's, as the night and the style show
	 *  them: 0 by day). */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	float GetMeteorRate() const { return MeteorRate; }

	/** True once a sky has been applied in this world. */
	UFUNCTION(BlueprintPure, Category = "Dream Sky")
	bool HasLighting() const { return bHasApplied; }

	/** Eases From toward To (colours and intensities; directions and the day phase are taken from To). */
	static FDreamSkyLighting BlendLighting(const FDreamSkyLighting& From, const FDreamSkyLighting& To, float Alpha);

	// ---- Sky modifiers ------------------------------------------------------------------------

	/**
	 * Adds a sky modifier, fading in over FadeInSeconds (below 0: the modifier's own FadeInSeconds). One already in the
	 * stack fades back in from where it stands.
	 */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Modifiers")
	void AddModifier(UDreamSkyModifier* Modifier, float FadeInSeconds = -1.0f);

	/**
	 * Adds a sky modifier for a while: it fades in (over FadeInSeconds; below 0, its own), stays in full HoldSeconds
	 * (below 0: its own HoldSeconds; 0: until removed) and fades out by itself. OnMoment tells of each step.
	 */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Modifiers")
	void PlayMoment(UDreamSkyModifier* Modifier, float HoldSeconds = -1.0f, float FadeInSeconds = -1.0f);

	/** A sky modifier a script added has faded in, begun to fade out, or left the stack. */
	UPROPERTY(BlueprintAssignable, Category = "Dream Sky|Modifiers")
	FOnDreamSkyMoment OnMoment;

	/** Fades a sky modifier out over FadeOutSeconds (below 0: its own FadeOutSeconds) and drops it. */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Modifiers")
	void RemoveModifier(UDreamSkyModifier* Modifier, float FadeOutSeconds = -1.0f);

	/**
	 * Holds a sky modifier at Alpha (0..1, times its MaxAlpha), reached over Seconds without the fade's shape: for a
	 * modifier something else drives, a player's distance to a place, say. Adds it when it is not in the stack; at 0 it
	 * stays in the stack until removed.
	 */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Modifiers")
	void SetModifierAlpha(UDreamSkyModifier* Modifier, float Alpha, float Seconds = 0.0f);

	/** Fades every sky modifier out (FadeOutSeconds below 0: each over its own) and drops them. */
	UFUNCTION(BlueprintCallable, Category = "Dream Sky|Modifiers")
	void ClearModifiers(float FadeOutSeconds = -1.0f);

	/** How much a sky modifier takes effect now (0 when it is not in the stack). */
	UFUNCTION(BlueprintPure, Category = "Dream Sky|Modifiers")
	float GetModifierAlpha(const UDreamSkyModifier* Modifier) const;

	/** The sky modifiers in the stack, in the order they go on (fading ones included). */
	UFUNCTION(BlueprintPure, Category = "Dream Sky|Modifiers")
	TArray<UDreamSkyModifier*> GetModifiers() const;

	/** Every entry of the stack as it stands, in the order they go on (one modifier held by two sources is two). */
	UFUNCTION(BlueprintPure, Category = "Dream Sky|Modifiers")
	TArray<FDreamSkyModifierView> GetModifierStack() const;

	/**
	 * Advances the modifiers' fades by DeltaTime seconds (with bAtOnce, as in cinematic updates, each is where it is
	 * heading at once) and applies those in effect, lowest priority first.
	 */
	void ApplyModifiers(FDreamSkyLighting& Lighting, FDreamSkyLook& InOutLook, float DeltaTime, bool bAtOnce = false);

	/**
	 * Holds a modifier at Alpha for this update on behalf of Source (the weather, the sky actor's conditions): one not
	 * held again in the next update leaves the stack. Kept apart from the same modifier added by script.
	 */
	void SetDrivenModifier(UDreamSkyModifier* Modifier, float Alpha, EDreamSkyModifierSource Source, int32 PriorityBoost = 0);

	/**
	 * Holds a modifier at Alpha on behalf of Holder until released (a sequence's section in one of its instances, say):
	 * driven anew each update, its priority raised by PriorityBoost. One modifier held twice by one source goes on once,
	 * at the larger alpha.
	 */
	void HoldModifier(const void* Holder, const void* Instance, UDreamSkyModifier* Modifier, float Alpha, EDreamSkyModifierSource Source, int32 PriorityBoost = 0);
	/** Lets go what Holder held in Instance (HoldModifier). */
	void ReleaseModifier(const void* Holder, const void* Instance);
	/** Modifiers held by holders now (HoldModifier). */
	int32 GetNumHeldModifiers() const { return HeldModifiers.Num(); }

	/** A sky moment volume came into the world, or went (ADreamSkyMomentVolume does it). */
	void RegisterMomentVolume(ADreamSkyMomentVolume* Volume);
	void UnregisterMomentVolume(ADreamSkyMomentVolume* Volume);

private:
	friend class FDreamSkyCloudViewExtension;

	void Update(UDreamWorldSubsystem& Clock, float DeltaTime);
	/**
	 * The eclipses in the look (as the sun and the moon line up, through the modifiers) onto the lighting and the dome:
	 * the sun's light taken as its disk is covered, the sky's with it near totality; the moon's failing in the umbra. A
	 * coverage a modifier set gets the moon (or the umbra) a place to stand at.
	 */
	void UpdateScreen(const UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce);
	/** Each effect's directing (GetDirected), from the style and the modifiers at their present shares. */
	void UpdateDirected(const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce);
	/** The layers' looks dissolving into the ones UpdateDirected gave them (Was: the looks before, WasSeconds: their
	 *  dissolve times). */
	void UpdateLookDissolve(const EDreamSkyLayerLook* Was, const float* WasSeconds, float DeltaTime, bool bAtOnce);
	/** Where the modifiers hold the sun, and the clock stood still while one asks for it (bPauseClock). */
	void UpdateSunPin(UDreamWorldSubsystem& Clock);
	/** The moment volumes' and the holders' modifiers into the stack, by where the view is. */
	void TakeHeldModifiers(const UDreamWorldSubsystem& Clock);
	/** Where the modifiers take the sun's three ways from where it is (FDreamSkySunSplit; DreamSkySunSplit.cpp). */
	void UpdateSunSplit(UDreamWorldSubsystem& Clock);
	/** LensSunReach: the traces from the view toward the sun, while the lens leak or dirt is drawn. */
	void UpdateLensSunReach(const UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce);
	/** LensTemperature and LensFog: the lens following the air round it, the mist over the difference. */
	void UpdateLensFog(const UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, float DeltaTime, bool bAtOnce);
	void ApplyEclipses(FDreamSkyLighting& Lighting, FDreamSkyLook& InOutLook, const UDreamSkyStyle& Style, const FDreamCelestialState& Celestial, FDreamSkyWhy* OutWhy = nullptr) const;
	/** The modifiers' post processes on the sky actor, weighted by their alpha (made and dropped as they come and go). */
	void UpdateModifierPostProcess(ADreamSky* Sky);
	void CaptureSnapshot(FDreamWorldSnapshot& Snapshot) const;
	void ApplySnapshot(const FDreamWorldSnapshot& Snapshot);
	FDreamSkyActiveModifier* FindModifier(const UDreamSkyModifier* Modifier, EDreamSkyModifierSource Source = EDreamSkyModifierSource::Script);
	FDreamSkyActiveModifier& FindOrAddModifier(UDreamSkyModifier* Modifier, EDreamSkyModifierSource Source = EDreamSkyModifierSource::Script);
	/** The weather's sky modifiers (FDreamWorldEnvironment::SkyModifiers) into the stack. */
	void TakeWeatherModifiers(const FDreamWorldEnvironment& Environment);
	/** bRendererDrawsClouds: the sky cloud renderer draws the clouds (ADreamSky::DrawsClouds); bFlatClouds: the dome draws
	 *  the flat clouds instead (ADreamSky::DrawsFlatClouds). */
	void WriteParameters(UDreamWorldSubsystem& Clock, const UDreamSkyStyle& Style, bool bRendererDrawsClouds, bool bFlatClouds);
	void LogLighting(UDreamWorldSubsystem& Clock);
	bool RecaptureIfChanged();

	TArray<TWeakObjectPtr<ADreamSky>> Skies;
	/** The lighting as eased toward the style's (the easing's state). */
	FDreamSkyLighting Eased;
	/** That with the modifiers on it: what the sky applies (and, for the frame, the flash). */
	FDreamSkyLighting Applied;
	FDreamSkyLook Look;
	float ScreenWetness = 0.0f;
	float ScreenFrost = 0.0f;
	float LensSunReach = 1.0f;
	float LensFog = 0.0f;
	float LensTemperature = 20.0f;
	bool bLensTemperatureSet = false;
	float HeatHaze = 0.0f;
	float Mirage = 0.0f;
	/** The rain in the air, 0..1: as it falls, lingering once it stops. */
	float RainInAir = 0.0f;
	float Rainbow = 0.0f;
	float RainbowLight = 0.0f;
	float RainbowRainHere = 0.0f;
	float RainbowFineness = 0.0f;
	FDreamSkyDirecting Directed[int32(EDreamSkyDirected::Num)];
	EDreamSkyLayerLook LayerLooks[int32(EDreamSkyLayer::Num)] = {};
	/** The looks dissolving from (GetLayerLookFrom), how far (GetLayerLookMix), over how long; each layer's dissolve time
	 *  as the modifier that set its look asks (0 the style's). */
	EDreamSkyLayerLook LayerLooksFrom[int32(EDreamSkyLayer::Num)] = {};
	float LayerLookSeconds[int32(EDreamSkyLayer::Num)] = {};
	float LookMix = 1.0f;
	float LookDissolveSeconds = 0.0f;
	bool bLooksSet = false;
	/** The modifier each layer's look is from (GetLayerLookMoment). */
	FName LayerLookMoments[int32(EDreamSkyLayer::Num)];
	/** The dome in a look of its own (the bridge's FDomeOwn): its share of the gradient, its colours over the style's. */
	bool bDomeOwn = false;
	/** Where the dome draws its own colours (DDW_DomeZenith's a): up to 1 under that share of a dissolve's pixels (1
	 *  all), from 2 over the share less 2 (dissolving out of them). */
	float DomeOwnShare = 0.0f;
	float DomeShare = 0.0f;
	FLinearColor DomeRatio[3] = { FLinearColor::White, FLinearColor::White, FLinearColor::White };
	/** Why each directed effect shows as much as it does (GetWhy). */
	FDreamSkyWhy Why[int32(EDreamSkyDirected::Num)];
	/** The effects shown for a preview, a bit each (SetPreview). */
	uint32 Previews = 0;
	float OpticsToday[int32(FDreamSkyOpticsDays::EWhich::Num)] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
	float GloryInFog = 0.0f;
	float GloryOnClouds = 0.0f;
	float SunPillar = 0.0f;
	float GreenFlash = 0.0f;
	/** The sun's upper edge as drawn (degrees over the horizon) the tick before, for how fast it moves. */
	float LastSunEdge = 0.0f;
	/** How bright the style draws the sun's disk (luminance) the tick before, for how fast it fades. */
	float LastSunShown = 0.0f;
	bool bHasSunEdge = false;
	float MilkyWayVisibility = 0.0f;
	float NightSkyThroughShare = 1.0f;
	FDreamSkyShowerActivity MeteorShower;
	float MeteorRate = 0.0f;
	bool bHasApplied = false;
	/** The sky's clouds are toon or painted (the aurora then draws in their banded tones). */
	bool bStylizedClouds = false;
	/** The sky's look as a whole, as last written. */
	EDreamSkyCloudLook SkyLook = EDreamSkyCloudLook::Toon;
	/** A painted dome's painting, as last written (the dome's material holds it). */
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> Painting;
	uint32 LastJumpSerial = 0;
	FDelegateHandle TickHandle;
	FDelegateHandle CaptureHandle;
	FDelegateHandle ApplyHandle;

	UPROPERTY(Transient)
	TArray<FDreamSkyActiveModifier> Modifiers;
	struct FHeldModifier
	{
		TWeakObjectPtr<UDreamSkyModifier> Modifier;
		float Alpha = 0.0f;
		EDreamSkyModifierSource Source = EDreamSkyModifierSource::Sequence;
		int32 PriorityBoost = 0;
	};
	TMap<TPair<const void*, const void*>, FHeldModifier> HeldModifiers;
	TArray<TWeakObjectPtr<ADreamSkyMomentVolume>> MomentVolumes;
	uint32 NextModifierOrder = 0;
	/** Counts the updates (for the driven modifiers). From 1: an entry not yet driven has 0, so it is never "driven again". */
	uint32 UpdateSerial = 1;
	/** The sky actor the modifiers' post processes are on. */
	TWeakObjectPtr<ADreamSky> ModifierPostProcessSky;
	TWeakObjectPtr<UDreamWorldSubsystem> ClockSubsystem;
	TSharedPtr<FDreamSkyCloudViewExtension, ESPMode::ThreadSafe> CloudViewExtension;
	/** What the sky cloud renderer reads: the clouds' noise and the weather map (loaded when it first draws). */
	UPROPERTY(Transient)
	TObjectPtr<UTexture> CloudNoise;
	UPROPERTY(Transient)
	TObjectPtr<UTexture> WeatherMap;
	/** The panorama of the clouds the renderer draws for the dome's sky light capture (RT_DreamCloudPanorama). */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> CloudPanorama;
	/** The panorama is shared by every world: this world draws it only while it owns it (it redraws every few frames). */
	DreamWorld::SharedTargets::FWriter PanoramaWriter;

	int32 RecaptureTask = 0;
	FLinearColor CapturedZenith = FLinearColor::Transparent;
	FLinearColor CapturedHorizon = FLinearColor::Transparent;
	float CapturedHaze = 0.0f;
	double LastLightingLog = -1.0e9;
};
