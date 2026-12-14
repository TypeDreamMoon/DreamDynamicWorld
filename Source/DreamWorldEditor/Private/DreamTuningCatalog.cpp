// Copyright DreamMoon. All Rights Reserved.

#include "DreamTuningCatalog.h"
#include "DreamSky.h"
#include "DreamSkyStyle.h"
#include "DreamSkyDirecting.h"
#include "DreamSkyModifier.h"
#include "DreamWaterCoast.h"
#include "DreamWaterHydro.h"
#include "DreamWaterInteraction.h"
#include "DreamWaterSubsystem.h"
#include "DreamWaterSurface.h"
#include "DreamWaterfall.h"

#include "Algo/AnyOf.h"
#include "Misc/PackageName.h"
#include "UObject/EnumProperty.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "DreamTuning"

namespace DreamWorld::Tuning::CatalogImpl
{
	static const TCHAR* const AtmosphereSettings = TEXT("/Script/DreamAtmosphere.DreamAtmosphereSettings");
	static const TCHAR* const WeatherEffectsSettings = TEXT("/Script/DreamWeatherFX.DreamWeatherFXSettings");
	static const TCHAR* const WeatherSettings = TEXT("/Script/DreamWeather.DreamWeatherSettings");
	static const TCHAR* const WindSettings = TEXT("/Script/DreamWind.DreamWindSettings");
	static const TCHAR* const SurfaceSettings = TEXT("/Script/DreamSurface.DreamSurfaceSettings");
	static const TCHAR* const AudioSettings = TEXT("/Script/DreamWeatherAudio.DreamWeatherAudioSettings");
	static const TCHAR* const WorldSettings = TEXT("/Script/DreamDynamicWorld.DreamWorldSettings");
	static const TCHAR* const WindGlobalActor = TEXT("/Script/DreamWind.DreamWindGlobal");
	static const TCHAR* const WeatherActor = TEXT("/Script/DreamWeather.DreamWeather");

	static FVariable MakeVariable(const TCHAR* Name, EVariableUse Use, const FText& Effect)
	{
		FVariable Variable;
		Variable.Name = Name;
		Variable.Use = Use;
		Variable.Effect = Effect;
		return Variable;
	}

	/** The one that sets an effect's strength, on or off in the style. */
	static FVariable MakeStrength(const TCHAR* Name)
	{
		return MakeVariable(Name, EVariableUse::Replaces,
			LOCTEXT("StrengthEffect", "it sets how strong the effect is (0 is none), whether or not it is enabled here"));
	}

	/** A struct of the style: its settings in two lists (all of them, unless the rest are its advanced ones). */
	static FPart StyleStruct(const TCHAR* Struct, TArray<FName> Common, TArray<FName> Advanced = {}, bool bRestAdvanced = true)
	{
		FPart Part;
		Part.Struct = Struct;
		Part.Common = MoveTemp(Common);
		Part.Advanced = MoveTemp(Advanced);
		Part.bRestAdvanced = bRestAdvanced;
		return Part;
	}

	/** Settings of the style's own (not in a struct of their own). */
	static FPart StyleOwn(TArray<FName> Common, TArray<FName> Advanced = {})
	{
		FPart Part;
		Part.Common = MoveTemp(Common);
		Part.Advanced = MoveTemp(Advanced);
		return Part;
	}

	/** Settings of the level's Dream Sky, its own or in a struct of it. */
	static FPart Sky(const TCHAR* Struct, TArray<FName> Common, TArray<FName> Advanced = {})
	{
		FPart Part = StyleOwn(MoveTemp(Common), MoveTemp(Advanced));
		Part.Layer = ELayer::Level;
		Part.Struct = Struct;
		return Part;
	}

	/** Project settings. */
	static FPart Project(const TCHAR* Settings, TArray<FName> Common, TArray<FName> Advanced = {})
	{
		FPart Part = StyleOwn(MoveTemp(Common), MoveTemp(Advanced));
		Part.Layer = ELayer::Project;
		Part.Settings = Settings;
		return Part;
	}

	/** Project settings in a struct of the settings ("Rates"). */
	static FPart ProjectStruct(const TCHAR* Settings, const TCHAR* Struct, TArray<FName> Common, TArray<FName> Advanced = {})
	{
		FPart Part = Project(Settings, MoveTemp(Common), MoveTemp(Advanced));
		Part.Struct = Struct;
		return Part;
	}

	/** Settings of an actor in the level other than the Dream Sky, its own or in a struct of it. */
	static FPart InLevel(const TCHAR* Actor, const TCHAR* Struct, TArray<FName> Common, TArray<FName> Advanced = {})
	{
		FPart Part = Sky(Struct, MoveTemp(Common), MoveTemp(Advanced));
		Part.Actor = Actor;
		return Part;
	}

	/** The Dream Sky's overrides of the card's settings (an override struct of it), each with its own switch. */
	static FPart Overrides(const TCHAR* Struct, TArray<FName> Values)
	{
		FPart Part = Sky(Struct, MoveTemp(Values));
		Part.bOverrides = true;
		return Part;
	}

	static FPart Looking(FPart Part, EDreamSkyCloudLook Look)
	{
		Part.Look = Look;
		return Part;
	}

	static TArray<FCard> MakeCards()
	{
		TArray<FCard> Cards;
		auto Add = [&Cards](ECategory Category, FName Member, const FText& Title, FName Switch, TArray<FPart> Parts, TArray<FVariable> Variables = {}) -> FCard&
		{
			FCard& Card = Cards.AddDefaulted_GetRef();
			Card.Member = Member;
			Card.Category = Category;
			Card.Title = Title;
			Card.Switch = Switch;
			Card.Parts = MoveTemp(Parts);
			Card.Variables = MoveTemp(Variables);
			return Card;
		};
		/** A card of a struct of the style alone, every setting of it on the two lists (the lens page's). */
		auto AddLens = [&Add](FName Member, const FText& Title, FName Switch, TArray<FName> Common, TArray<FName> Advanced, TArray<FVariable> Variables)
		{
			Add(ECategory::Lens, Member, Title, Switch, { StyleStruct(*Member.ToString(), MoveTemp(Common), MoveTemp(Advanced), false) }, MoveTemp(Variables));
		};
		/** A card of a struct of the style alone, its settings but the common ones advanced. */
		auto AddStruct = [&Add](ECategory Category, FName Member, const FText& Title, FName Switch, TArray<FName> Common)
		{
			Add(Category, Member, Title, Switch, { StyleStruct(*Member.ToString(), MoveTemp(Common)) });
		};

		// Time, sun and moon.
		Add(ECategory::Time, "Clock", LOCTEXT("ClockCard", "Clock"), NAME_None,
			{
				Sky(TEXT(""), { "TimeOfDay" }),
				Sky(TEXT("Clock"), { "DayLengthMinutes", "bAnimate", "bAnimateInEditor" }, { "StartTime", "Seed", "Calendar" }),
			});
		Add(ECategory::Time, "Celestial", LOCTEXT("CelestialCard", "Place, Sunrise and Sunset"), NAME_None,
			{
				Sky(TEXT("Clock.Celestial"), { "Mode", "City", "Latitude", "Longitude", "SunriseHour", "SunsetHour", "NoonElevation" },
					{ "NorthYaw", "UtcOffsetHours", "DaylightSaving", "bMoonOppositeSun" }),
				Sky(TEXT(""), {}, { "bSeaHorizon" }),
			});
		Add(ECategory::Time, "Sun", LOCTEXT("SunCard", "Sun"), NAME_None,
			{
				StyleOwn({ "SunDiskSize", "SunIlluminance", "SunLightColor" }, { "SunDiskColor", "SunHaloColor", "SunHaloExponent", "SunDiskScale", "SunDiskInSkyLight" }),
				StyleStruct(TEXT("SunGlow"), { "Strength" }),
				Overrides(TEXT("LightOverrides"), { "SunIntensity", "SunSourceAngle", "SunDiskSize" }),
			});
		Add(ECategory::Time, "Moon", LOCTEXT("MoonCard", "Moon"), NAME_None,
			{
				// (Its directing first, and how a directed moon shows by day under it.)
				StyleOwn({ "MoonDirecting", "MoonByDay", "MoonDiskSize", "MoonIlluminance", "MoonLightColor", "MoonPhaseDimming", "bNightLightAlwaysUp" },
					{ "MoonDiskColor", "MoonHaloColor", "MoonHaloExponent", "MoonDiskScale", "MoonTerminatorSoftness", "MoonEarthshine",
						"MoonDiffuseSourceAngle", "MoonFace", "MoonMaria", "MoonDustTint", "MoonlightCloudSaturation" }),
				Overrides(TEXT("LightOverrides"), { "MoonIntensity", "MoonSourceAngle", "MoonDiskSize" }),
			});
		AddStruct(ECategory::Time, "Eclipse", LOCTEXT("EclipseCard", "Eclipses"), NAME_None, { "bFromSunAndMoon", "Corona", "BloodMoonLight", "BloodMoonColor" });
		Add(ECategory::Time, "Behaviour", LOCTEXT("BehaviourCard", "Times of Day and Lights"), NAME_None,
			{
				StyleOwn({ "bMoonCastsShadows" }, { "DayBottom", "TwilightTop", "NightTop", "NightBottom", "LightResponseTime", "LightRotationThreshold" }),
				Overrides(TEXT("LightOverrides"), { "bMoonCastsShadows", "ShadowDistance", "ShadowCascades", "ContactShadowLength", "VolumetricScattering" }),
			});

		// Sky and lighting.
		Add(ECategory::Sky, "Dome", LOCTEXT("DomeCard", "Sky Colours"), NAME_None, { StyleOwn({ "ZenithColor", "HorizonColor", "GroundColor" }, { "HorizonExponent" }) });
		AddStruct(ECategory::Sky, "Grade", LOCTEXT("GradeCard", "Colour Grade"), NAME_None, { "Exposure", "Saturation", "Contrast", "Tint", "HueShift" });
		Add(ECategory::Sky, "Ambient", LOCTEXT("AmbientCard", "Ambient Light"), NAME_None,
			{
				StyleOwn({ "SkyLightIntensity", "NightAmbientFloor" }, { "AmbientScale" }),
				Sky(TEXT(""), {}, { "SkyLightSource", "SkyLightCubemap", "SkyLightCubemapScale" }),
				Overrides(TEXT("AmbientOverrides"), { "SkyLightIntensity" }),
			});
		Add(ECategory::Sky, "Exposure", LOCTEXT("ExposureCard", "Exposure"), NAME_None,
			{
				StyleOwn({ "ExposureMode", "ExposureEV100" }, { "ExposureAutoRange", "ExposureSpeedUp", "ExposureSpeedDown" }),
				Overrides(TEXT("ExposureOverrides"), { "Mode", "Compensation", "AutoRange", "AutoSpeedUp", "AutoSpeedDown" }),
			});
		Add(ECategory::Sky, "WeatherLight", LOCTEXT("WeatherLightCard", "Overcast and Storms"), NAME_None,
			{ StyleOwn({ "OvercastLightDimming", "StormDarkening", "OvercastDesaturation" }, { "OvercastExposureLift", "StormExposureDrop" }) });
		Add(ECategory::Sky, "Interior", LOCTEXT("InteriorCard", "Indoors"), NAME_None,
			{ StyleOwn({ "InteriorExposureLift", "InteriorSkyLightScale" }, { "bInteriorFill", "InteriorFill", "InteriorDirectionalScale" }) });
		AddStruct(ECategory::Sky, "Atmosphere", LOCTEXT("AtmosphereCard", "Atmospheric Scattering"), NAME_None, {});
		Add(ECategory::Sky, "AtmosphereLights", LOCTEXT("AtmosphereLightsCard", "Atmosphere Lights"), NAME_None,
			{
				Project(AtmosphereSettings, { "SunIlluminance", "MoonIlluminance" },
					{ "SunColor", "MoonColor", "MoonSkyIlluminance", "bAerialPerspective", "AerialMaxDistance", "AerialDistanceScale", "SkyDistance", "SeaLevel" }),
			});
		AddStruct(ECategory::Sky, "PaintedSky", LOCTEXT("PaintedSkyCard", "Painted Sky"), NAME_None, { "Panorama", "Coverage", "Tint" });

		// Clouds.
		Add(ECategory::Clouds, "Clouds", LOCTEXT("CloudsCard", "Cloud Cover and Shape"), NAME_None,
			{
				StyleOwn({ "CloudCoverage", "CloudScale", "CloudHighCover", "CloudLayerHeight", "CloudSpeed", "CloudDirection" },
					{ "CloudDiurnal", "CloudEveningFrom", "CloudEveningGrowth", "CloudEveningCoherence", "CloudEdgeWander", "CloudSheetEdge", "CloudShowerTowers", "CloudTowerBillow", "CloudDeckRelief",
						"CloudRainCurtains", "CloudRainLean", "CloudRainSheets", "CloudErosion",
						"CloudDetail", "CloudHighAltitude", "CloudHighScale", "CloudHighOpacity", "CloudFormationSpeed", "StormCellLife" }),
				Overrides(TEXT("CloudOverrides"), { "Coverage", "Scale", "BaseAltitude", "Speed", "FormationSpeed", "Direction", "Diurnal", "Erosion", "Detail", "HighCover" }),
			});
		Add(ECategory::Clouds, "CloudColours", LOCTEXT("CloudColoursCard", "Cloud Colours"), NAME_None,
			{
				StyleOwn({ "CloudLitColor", "CloudShadowColor", "CloudSkyTint", "CloudSunGlow" },
					{ "CloudRim", "CloudAfterglow", "CloudOpacity", "StormCloudDarkening", "bCloudColorsAbsolute", "bCloudMatchStyleBrightness", "CloudLitScale", "CloudShadeScale",
						"CloudLitToStyle", "CloudShadeToStyle", "PaintedCloudLitToStyle", "PaintedCloudShadeToStyle", "PaintedCloudLitScale", "PaintedCloudShadeScale" }),
				Overrides(TEXT("CloudOverrides"), { "StormDarkening" }),
			});
		Add(ECategory::Clouds, "CloudDistance", LOCTEXT("CloudDistanceCard", "Distance and Shadows"), NAME_None,
			{
				StyleOwn({ "CloudVisibility", "StylizedCloudShadow" }, { "CloudHazeHeight", "CloudShadowReach" }),
				Sky(TEXT(""), {}, { "CloudShadowTracingDistance", "CloudSunScattering" }),
				Overrides(TEXT("CloudOverrides"), { "Visibility", "GroundShadow" }),
			});
		Add(ECategory::Clouds, "CloudLook", LOCTEXT("CloudLookCard", "Cloud Look"), NAME_None,
			{
				Looking(StyleStruct(TEXT("RealisticClouds"), { "Extinction", "Albedo", "Glow", "ShadeTint" }), EDreamSkyCloudLook::Realistic),
				Looking(Overrides(TEXT("CloudOverrides"), { "Extinction", "Glow", "BaseGlow" }), EDreamSkyCloudLook::Realistic),
				Looking(StyleStruct(TEXT("PaintedClouds"), { "Extinction", "PaintGain", "EdgeSoftness", "LitTint", "ShadeTint", "SilverLining" }), EDreamSkyCloudLook::Painted),
				Looking(Overrides(TEXT("CloudOverrides"), { "Extinction", "PaintGain", "EdgeSoftness", "HalfToneAt", "LitToneAt", "ToneSoftness", "SilverLining" }), EDreamSkyCloudLook::Painted),
				Looking(StyleOwn({ "CloudBands" }), EDreamSkyCloudLook::Toon),
				Looking(StyleStruct(TEXT("ToonClouds"), { "Bands", "HalfToneMix", "HalfToneTint", "RimStrength" }), EDreamSkyCloudLook::Toon),
			}).bLookMenu = true;
		AddStruct(ECategory::Clouds, "FlatClouds", LOCTEXT("FlatCloudsCard", "Flat Clouds"), "bEnabled", { "bEnabled", "Opacity", "Scale" });
		AddStruct(ECategory::Clouds, "CloudClearing", LOCTEXT("CloudClearingCard", "Clearing Around the Sun and Moon"), "bEnabled", { "bEnabled", "Radius" });

		// Fog and light shafts.
		Add(ECategory::Fog, "Fog", LOCTEXT("FogCard", "Height Fog"), NAME_None,
			{
				StyleOwn({ "FogDensity", "FogBrightness", "FogMaxOpacity" }, { "FogHeightFalloff", "InteriorFogStart" }),
				Overrides(TEXT("AmbientOverrides"), { "FogDensity", "FogHeightFalloff", "FogMaxOpacity", "FogStartDistance", "bVolumetricFog", "VolumetricFogDistance", "VolumetricFogExtinction" }),
			});
		Add(ECategory::Fog, "WeatherFog", LOCTEXT("WeatherFogCard", "Fog by the Weather"), NAME_None,
			{
				StyleOwn({ "WeatherFogScale", "FogSkyHaze", "DustFogScale" }, { "FogNeutral", "FogExposureLift", "DustExposureLift", "DustSkyHaze" }),
				Project(WeatherEffectsSettings, {}, { "FogDensityScale", "FogForwardScattering" }),
			});
		AddStruct(ECategory::Fog, "LightShafts", LOCTEXT("LightShaftsCard", "Light Shafts"), NAME_None, { "Intensity", "Density", "Distance" });

		// Atmospheric optics.
		Add(ECategory::Optics, "OpticsDays", LOCTEXT("OpticsDaysCard", "Optics by the Day"), "bEnabled",
			{ StyleStruct(TEXT("OpticsDays"), { "bEnabled" }), StyleOwn({ "OpticsSaturation" }) });
		AddStruct(ECategory::Optics, "Rainbow", LOCTEXT("RainbowCard", "Rainbows and Fogbows"), "bEnabled", { "bEnabled", "Intensity", "SecondBow", "bFollowRain" });
		AddStruct(ECategory::Optics, "Halos", LOCTEXT("HalosCard", "Halos and Sun Dogs"), "bEnabled", { "bEnabled", "Intensity", "SunDogs", "Corona" });
		AddStruct(ECategory::Optics, "SunPillar", LOCTEXT("SunPillarCard", "Sun Pillar"), "bEnabled", { "bEnabled", "Intensity", "Height" });
		AddStruct(ECategory::Optics, "Glory", LOCTEXT("GloryCard", "Glory"), "bEnabled", { "bEnabled", "Intensity", "Radius" });
		AddStruct(ECategory::Optics, "Iridescence", LOCTEXT("IridescenceCard", "Iridescent Clouds"), "bEnabled", { "bEnabled", "Intensity" });
		AddStruct(ECategory::Optics, "GreenFlash", LOCTEXT("GreenFlashCard", "Green Flash"), "bEnabled", { "bEnabled", "Intensity", "Tint" });
		AddStruct(ECategory::Optics, "EarthShadow", LOCTEXT("EarthShadowCard", "Earth's Shadow and Belt of Venus"), "bEnabled", { "bEnabled", "Strength" });
		AddStruct(ECategory::Optics, "HorizonRefraction", LOCTEXT("HorizonRefractionCard", "Refraction at the Horizon"), "bEnabled", { "bEnabled" });
		AddStruct(ECategory::Optics, "HeatHaze", LOCTEXT("HeatHazeCard", "Heat Haze and Mirages"), "bEnabled", { "bEnabled", "Intensity", "Mirage" });

		// The lens.
		AddLens("LensFlare", LOCTEXT("LensFlareCard", "Lens Flare"), NAME_None,
			{ "Preset", "Intensity", "Threshold", "Tint" },
			{ "Ghosts", "Halo", "HaloRadius", "Dispersion" },
			{
				MakeVariable(TEXT("DreamSky.LensFlare"), EVariableUse::Scales, LOCTEXT("FlareScaleEffect", "it multiplies how bright the flare is (0 is none)")),
				MakeVariable(TEXT("DreamSky.LensFlare.Preset"), EVariableUse::Replaces,
					LOCTEXT("FlarePresetEffect", "it picks the preset (0 none, 1 natural, 2 anamorphic, 3 stylized), whatever is picked here")),
				MakeVariable(TEXT("DreamSky.LensFlare.Debug"), EVariableUse::Debugs, LOCTEXT("FlareDebugEffect", "it draws two debug bars over the view")),
			});
		AddLens("LensGlare", LOCTEXT("LensGlareCard", "Star Bursts and Streaks"), "bEnabled",
			{ "bEnabled", "Threshold", "Star", "StarLength", "Streak", "StreakLength" },
			{ "Knee", "MaxBrightness", "Blades", "Rotation", "StreakTint", "SunStar", "SunRays", "SunStarLength" },
			{ MakeStrength(TEXT("DreamSky.LensGlare")) });
		AddLens("LightPillars", LOCTEXT("LightPillarsCard", "Light Pillars"), "bEnabled",
			{ "Directing", "bEnabled", "Intensity", "Length", "Tint" },
			{ "DownShare", "Width", "DarkFrom", "DarkBelow" },
			{
				MakeStrength(TEXT("DreamSky.LightPillars")),
				MakeVariable(TEXT("DreamSky.LightPillars.Ice"), EVariableUse::Replaces,
					LOCTEXT("PillarIceEffect", "it sets how much ice there is in the air for them, whatever the weather")),
			});
		AddLens("LensLeak", LOCTEXT("LensLeakCard", "Light Leaks"), "bEnabled",
			{ "bEnabled", "Intensity", "Veil", "Ghosts", "Arc" },
			{ "FieldDegrees", "HandoverDegrees", "ShadeDistance", "ShadeSeconds", "Fringe" },
			{
				MakeStrength(TEXT("DreamSky.LensLeak")),
				MakeVariable(TEXT("DreamSky.LensLeak.Fringe"), EVariableUse::Replaces,
					LOCTEXT("LeakFringeEffect", "it sets how far the leaking light parts the picture's colours, whatever Fringe is here")),
			});
		AddLens("LensDirt", LOCTEXT("LensDirtCard", "Lens Dirt"), "bEnabled",
			{ "bEnabled", "Intensity", "Scale", "Tint", "Texture" },
			{ "AheadShare", "FieldDegrees", "WetFull", "WetTexture" },
			{ MakeStrength(TEXT("DreamSky.LensDirt")) });
		AddLens("LensFog", LOCTEXT("LensFogCard", "Lens Fogging"), "bEnabled",
			{ "bEnabled", "Intensity", "Blur", "Whiten", "Tint" },
			{ "FogsAbove", "FullAbove", "IndoorTemperature", "WarmSeconds", "FormSeconds" },
			{
				MakeStrength(TEXT("DreamSky.LensFog")),
				MakeVariable(TEXT("DreamSky.LensFog.Amount"), EVariableUse::Replaces,
					LOCTEXT("FogAmountEffect", "it sets how fogged the lens is, whatever the weather")),
			});
		AddLens("LensSplash", LOCTEXT("LensSplashCard", "Lens Splashes"), "bEnabled",
			{ "bEnabled", "WaterSeconds", "MudSeconds", "SnowSeconds", "Refraction" },
			{ "SnowMeltSeconds", "MeltsAbove", "RainWashes", "MudTint", "MudOpacity", "SnowTint" },
			{ MakeVariable(TEXT("DreamSky.LensSplash"), EVariableUse::Allows, LOCTEXT("SplashEffect", "new splashes are ignored")) });
		AddLens("ScreenDroplets", LOCTEXT("ScreenDropletsCard", "Screen Droplets"), "bEnabled",
			{ "bEnabled", "Intensity", "DropSize", "Refraction" },
			{ "WetSeconds", "DrySeconds" },
			{ MakeStrength(TEXT("DreamSky.ScreenDroplets")) });
		AddLens("ScreenFrost", LOCTEXT("ScreenFrostCard", "Screen Frost"), "bEnabled",
			{ "bEnabled", "Intensity", "CrystalSize", "Blur", "Tint" },
			{ "Refraction", "StartsBelow", "FullBelow", "FreezeSeconds", "MeltSeconds", "LingerSeconds" },
			{ MakeStrength(TEXT("DreamSky.ScreenFrost")) });

		// The night sky.
		Add(ECategory::NightSky, "Stars", LOCTEXT("StarsCard", "Stars"), NAME_None,
			{ StyleOwn({ "StarIntensity", "StarField", "StarSize", "StarTwinkle" }, { "StarDensity", "StarContrast", "StarDimmest", "StarTwinkleSpeed", "StylizedStarCells", "StylizedStarSizeMin", "StylizedStarSizeMax", "CatalogueStarBrightest" }) });
		AddStruct(ECategory::NightSky, "MilkyWay", LOCTEXT("MilkyWayCard", "Milky Way"), "bEnabled", { "bEnabled", "Intensity", "Tint" });
		Add(ECategory::NightSky, "NightSkyThrough", LOCTEXT("NightSkyThroughCard", "Seeing the Night Sky"), NAME_None,
			{ StyleOwn({ "NightSkyFogHides", "NightSkyCloudHides" }, { "NightSkyHazeExponent", "MoonThroughHaze" }) });
		AddStruct(ECategory::NightSky, "Aurora", LOCTEXT("AuroraCard", "Aurora"), NAME_None, { "Brightness", "LowColor", "HighColor", "Speed", "ArtisticPresence" });
		AddStruct(ECategory::NightSky, "NightGlow", LOCTEXT("NightGlowCard", "Airglow and Light Pollution"), NAME_None, { "Airglow", "LightPollution", "LightPollutionColor" });
		AddStruct(ECategory::NightSky, "Meteors", LOCTEXT("MeteorsCard", "Meteors"), "bEnabled", { "bEnabled", "SporadicPerHour", "Brightness" });
		AddStruct(ECategory::NightSky, "Noctilucent", LOCTEXT("NoctilucentCard", "Noctilucent Clouds"), "bEnabled", { "bEnabled", "Brightness", "Color", "ArtisticPresence" });

		// Weather and particles.
		Add(ECategory::Weather, "WeatherPreview", LOCTEXT("WeatherPreviewCard", "Weather in This Level"), NAME_None,
			{
				InLevel(WeatherActor, TEXT(""), { "EditorPreview", "Selector" }),
				Project(WeatherSettings, { "DefaultPreset" }, { "bRunWithoutWeatherActor" }),
			});
		Add(ECategory::Weather, "Temperature", LOCTEXT("TemperatureCard", "Temperature"), NAME_None,
			{ Project(WeatherSettings, { "MeanTemperature", "SeasonalAmplitude", "DiurnalAmplitude" }, { "WarmestHour", "LapseRatePer100m", "BaseHeight", "AllSnowBelow", "AllRainAbove" }) });
		Add(ECategory::Weather, "Precipitation", LOCTEXT("PrecipitationCard", "Rain and Snow"), NAME_None,
			{
				Project(WeatherEffectsSettings, { "bPrecipitation", "Rain", "Snow" }, { "bPrecipitationInEditor", "Hail", "Sleet" }),
				Project(WeatherSettings, {}, { "PrecipitationCloudCover", "PrecipitationStart", "PrecipitationStop", "RainFallSpeed", "RoofClearance" }),
			});
		Add(ECategory::Weather, "PrecipitationLook", LOCTEXT("PrecipitationLookCard", "How Rain and Snow Look"), NAME_None,
			{ Project(WeatherEffectsSettings, { "RainLook", "SnowLook" }, { "HailLook", "SleetLook", "DustLook" }) });
		Add(ECategory::Weather, "Lightning", LOCTEXT("LightningCard", "Lightning and Thunder"), NAME_None,
			{
				StyleOwn({ "LightningColor", "LightningLightIlluminance" }, { "LightningAmbient", "bLightningCastsShadows", "LightningExposureCompensation", "LightningReferenceEV" }),
				Project(WeatherSettings, { "StrikesPerMinute" },
					{ "StrikeRange", "StrikeViewBias", "FlashDuration", "FlashStrokes", "StrokeDecay", "FlashAfterglow", "ThunderSecondsPerKm", "LightningCloudDarkness", "LightningCloudCover" }),
				Project(WeatherEffectsSettings, { "bLightningBolts" }, { "LightningBolt", "BoltHeight", "BoltMaxDistance" }),
			});
		Add(ECategory::Weather, "DustDebris", LOCTEXT("DustDebrisCard", "Dust and Blown Leaves"), NAME_None,
			{
				StyleOwn({ "DustColor", "DustSunDimming" }),
				Project(WeatherEffectsSettings, { "DebrisPerSecond" },
					{ "Dust", "WindDebris", "DebrisWindSpeed", "DebrisSeasonAmount", "DebrisSpring", "DebrisSummer", "DebrisAutumn", "DebrisWinter" }),
			});
		Add(ECategory::Weather, "DiamondDust", LOCTEXT("DiamondDustCard", "Diamond Dust"), NAME_None,
			{ Project(WeatherEffectsSettings, { "DiamondDustPerSecond" }, { "DiamondDust", "DiamondDustTemperature", "DiamondDustMaxCloud" }) });

		// Wind.
		const TArray<FName> WindCommon = { "Direction", "Speed", "GustStrength", "TurbulenceStrength" };
		const TArray<FName> WindAdvanced = { "GustWavelength", "GustSpeedScale", "GustFrequency", "TurbulenceWavelength" };
		Add(ECategory::Wind, "LevelWind", LOCTEXT("LevelWindCard", "Wind in This Level"), NAME_None,
			{
				InLevel(WindGlobalActor, TEXT("Wind"), WindCommon, WindAdvanced),
				InLevel(WindGlobalActor, TEXT(""), { "Preset" }, { "BlendTime" }),
			});
		Add(ECategory::Wind, "DefaultWind", LOCTEXT("DefaultWindCard", "Default Wind"), NAME_None,
			{
				ProjectStruct(WindSettings, TEXT("DefaultWind"), WindCommon, WindAdvanced),
				Project(WindSettings, { "bEnabled" }, { "bTickInEditor", "Seed", "bShowDebugText" }),
			});
		Add(ECategory::Wind, "WeatherWind", LOCTEXT("WeatherWindCard", "Wind by the Weather"), NAME_None,
			{ Project(WeatherSettings, { "bDriveWind", "WindSpeedRange", "WindGustRange" }, { "bUseWindTerrainHeights" }) });
		Add(ECategory::Wind, "EngineWind", LOCTEXT("EngineWindCard", "Engine Wind and Camera Shake"), NAME_None,
			{
				Project(WindSettings, { "bDriveEngineWindSource" }, { "EngineWindSpeedScale", "EngineWindStrength" }),
				Project(WeatherEffectsSettings, { "bWindCameraShake" }),
			});
		Add(ECategory::Wind, "WindTerrain", LOCTEXT("WindTerrainCard", "Wind and Terrain"), NAME_None,
			{
				Project(WindSettings, { "bTerrainEnabled", "OcclusionStrength" }, { "TerrainSteerScale", "TerrainSpeedScale", "OcclusionRange", "OcclusionSlope", "DefaultTerrainMap" }),
				InLevel(WindGlobalActor, TEXT(""), {}, { "TerrainMap", "TerrainBakeBounds", "TerrainBakeSettings" }),
			});
		Add(ECategory::Wind, "WindFluid", LOCTEXT("WindFluidCard", "Wind Around Things"), NAME_None,
			{
				Project(WindSettings, { "bVolumeEnabled", "bFluid" },
					{ "FluidVorticity", "VolumeDecayTime", "bVolumeAdvect", "FluidMaxSpeed", "FluidNudgeTime", "VolumeBorderFade", "bVolumeSnapToVoxels",
						"FluidPressureRelaxation", "FluidCheckerboardDamping", "bFluidMacCormack", "FluidSpongeCells", "FluidSpongeTime", "bFluidDistanceField",
						"FluidWallThickness", "bFluidProbes", "FluidCellsBelowGround" }),
			});

		// Ground and water.
		Add(ECategory::Ground, "Surface", LOCTEXT("SurfaceCard", "Wet, Snowy and Dusty Ground"), NAME_None,
			{ Project(SurfaceSettings, { "bEnabled", "MaxSnowDepth", "PuddleScale", "bWindDrift" }, { "LowRadius", "MemoryHours", "StepMinutes" }) });
		Add(ECategory::Ground, "Wetting", LOCTEXT("WettingCard", "Getting Wet and Drying"), NAME_None,
			{ ProjectStruct(SurfaceSettings, TEXT("Rates"), { "WetHours", "DryHours", "FillHours", "DrainHours" }) });
		Add(ECategory::Ground, "SnowDust", LOCTEXT("SnowDustCard", "Snow and Dust Settling"), NAME_None,
			{ ProjectStruct(SurfaceSettings, TEXT("Rates"), { "SettleHours", "MeltHours", "DustHours" },
				{ "MeltToWater", "DustWashHours", "DustClearHours", "HailSettleHours", "HailMeltHours", "HailMeltToWater" }) });
		Add(ECategory::Ground, "IceFrost", LOCTEXT("IceFrostCard", "Ice and Frost"), NAME_None,
			{ ProjectStruct(SurfaceSettings, TEXT("Rates"), { "FreezeHours", "ThawHours" }, { "PuddleFreezeHours", "FrostHours", "RimeHours", "SunWarming", "SkyCooling" }) });
		Add(ECategory::Ground, "Grip", LOCTEXT("GripCard", "Grip Underfoot"), NAME_None,
			{ ProjectStruct(SurfaceSettings, TEXT("Grip"), { "Ice", "Snow", "Wet" }, { "FrozenPuddle", "Frost", "Puddle", "Hail" }) });
		Add(ECategory::Ground, "Trails", LOCTEXT("TrailsCard", "Footprints and Ripples"), NAME_None,
			{ Project(SurfaceSettings, { "PrintFadeHours", "RippleSeconds" }, { "SnowPrintBudget", "bKeepSnowPrintsUntilThaw", "PrintFillHours", "PrintWindHours", "WaveSpeed", "WaveSeconds", "FlowBackSeconds" }) });
		Add(ECategory::Ground, "PlantMotion", LOCTEXT("PlantMotionCard", "Interactive Plants"), NAME_None,
			{ Project(SurfaceSettings, { "bPlantInteraction", "PlantRecovery", "PlantPressReach", "PlantPartReach" },
				{ "PlantBlastResponse", "PlantWaveResponse", "PlantMistResponse", "bFollowPlantGround", "PlantGroundZ", "PlantHeightRange",
					"PlantLowFrequency", "PlantLowDamping", "PlantTallFrequency", "PlantTallDamping" }) },
			{ MakeVariable(TEXT("r.DreamSurface.Plants"), EVariableUse::Replaces,
				LOCTEXT("PlantMotionEffect", "0 leaves just the wind, 1 requests both fields. Low surface quality always uses wind alone")) });
		Add(ECategory::Ground, "GlassCaustics", LOCTEXT("GlassCausticsCard", "Light Through Wet Glass"), NAME_None,
			{ Project(SurfaceSettings, { "bGlassCaustics", "CausticSurfaceAlbedo" }, { "CausticReach", "CausticMaxWidth", "CausticFootprint", "CausticDepthRange" }) });

		// Sound.
		Add(ECategory::Sound, "SoundMaster", LOCTEXT("SoundMasterCard", "Weather Sound"), NAME_None,
			{ Project(AudioSettings, { "bEnabled", "bInEditor", "MasterVolume", "AmbienceVolume" },
				{ "bListenAtViewFocus", "SoundSet", "DefaultAmbience", "WeatherSoundClass", "OutdoorSoundClass", "VoiceGraph", "Sounds" }) });
		Add(ECategory::Sound, "Loudness", LOCTEXT("LoudnessCard", "Wind and Rain Loudness"), NAME_None,
			{ Project(AudioSettings, { "WindLoudSpeed" }, { "FullGust", "RainHeavyFrom", "RainHeavyFull", "FadeOutSeconds", "SurfaceRadius" }) });
		Add(ECategory::Sound, "SoundIndoors", LOCTEXT("SoundIndoorsCard", "Indoors"), NAME_None,
			{ Project(AudioSettings, { "InteriorMinVolume" }, { "MinCutoffHz" }) });
		Add(ECategory::Sound, "Thunder", LOCTEXT("ThunderCard", "Thunder"), NAME_None,
			{ Project(AudioSettings, { "ThunderMaxDistance", "bThunderDucking" },
				{ "ThunderNearDistance", "ThunderEdgeVolume", "ThunderInteriorMuffle", "MaxThunders", "ThunderDuckDb", "ThunderDuckSeconds" }) });

		// Quality and performance.
		Add(ECategory::Quality, "WorldUpdate", LOCTEXT("WorldUpdateCard", "Updates and the View Probe"), NAME_None,
			{ Project(WorldSettings, { "SchedulerBudgetMs" },
				{ "bTickInEditor", "DefaultClock", "bProbeViewOcclusion", "ProbeChannel", "ProbeDistance", "ProbeRoundSeconds", "ProbeResponseSeconds", "ProbeInteriorRange", "ProbeTeleportDistance", "ViewFocusWarnDistance" }) });
		Add(ECategory::Quality, "SkyTables", LOCTEXT("SkyTablesCard", "Sky Tables and Capture"), NAME_None,
			{
				Sky(TEXT(""), { "bRealTimeSkyCapture" }),
				Project(AtmosphereSettings, { "bEnabled" }, { "TransmittanceSize", "MultiScatteringSize", "SkySize", "SkySteps", "AerialVolumeSize", "AerialSteps", "AerialFarSlices", "Parameters" }),
			});
		Add(ECategory::Quality, "WindVolume", LOCTEXT("WindVolumeCard", "Wind Volume"), NAME_None,
			{ Project(WindSettings, { "VolumeResolution" },
				{ "VolumeVoxelSize", "MaxGpuSources", "FluidPressureIterations", "FluidFarPressureIterations", "FluidFarStepInterval", "MaxMovers", "MaxFluidShelters",
					"bVolumeFarLevel", "VolumeFarVoxelScale", "bRuntimeTerrain", "RuntimeNearExtent", "RuntimeNearResolution", "RuntimeFarExtent", "RuntimeFarResolution",
					"RuntimeFarShadowRange", "RuntimeShadowFadeBand", "RuntimeCaptureAltitude", "RuntimeRefreshStrips", "RuntimeRefreshInterval", "RuntimeShape" }) });
		Add(ECategory::Quality, "SurfaceMaps", LOCTEXT("SurfaceMapsCard", "Ground Maps"), NAME_None,
			{ Project(SurfaceSettings, { "bSurfaceMaps" },
				{ "NearMapExtent", "MapInterval", "IntegrateSlices", "CoverInterval", "CoverSoftness", "TrailExtent",
					"CausticMaxCasters", "CausticResolution", "CausticMaxDistance", "CausticRefreshSeconds" }) });
		Add(ECategory::Quality, "FallPaths", LOCTEXT("FallPathsCard", "Rain Fall Paths"), NAME_None,
			{ Project(WeatherEffectsSettings, { "PathCount" }, { "PathRefreshSeconds", "PathRadius", "PathForwardBias", "PathStartHeight", "PathMaxLength", "PathChannel", "UploadInterval" }) });
		Add(ECategory::Quality, "WeatherMap", LOCTEXT("WeatherMapCard", "Weather Map"), NAME_None,
			{ Project(WeatherSettings, { "bWeatherMap", "WeatherMapResolution" }, { "WeatherMapExtent", "WeatherMapInterval", "MaxMapZones" }) });

		// A directed effect's directing goes first on its card, from whichever of its lists it is on: an effect directed
		// later has its tier on its card and on the Directing page with nothing here told.
		for (FCard& Card : Cards)
		{
			if (Card.Parts.IsEmpty() || Card.Parts[0].Layer != ELayer::Style)
			{
				continue;
			}
			FPart& Part = Card.Parts[0];
			const UStruct* Owner = Part.SettingsStruct();
			for (const FName& Name : Part.All())
			{
				const FProperty* Property = Owner ? Owner->FindPropertyByName(Name) : nullptr;
				if (Property && IsDirecting(*Property))
				{
					Card.Directing = Name;
					Part.Advanced.Remove(Name);
					Part.Common.Remove(Name);
					Part.Common.Insert(Name, 0);
					break;
				}
			}
		}

		// The looks of the sky's layers, found by their struct: a card each on the Directing page, over the tiers, a row for
		// every layer the struct has (a layer given a look later shows with nothing here told).
		for (TFieldIterator<FStructProperty> It(UDreamSkyStyle::StaticClass()); It; ++It)
		{
			if (!IsLayerLooks(**It) || !IsEditable(**It))
			{
				continue;
			}
			TArray<FName> Layers;
			for (TFieldIterator<FProperty> Field(It->Struct); Field; ++Field)
			{
				if (IsEditable(**Field))
				{
					Layers.Add(Field->GetFName());
				}
			}
			Add(ECategory::Directing, It->GetFName(), LOCTEXT("LooksCard", "Looks"), NAME_None, { StyleStruct(*It->GetName(), MoveTemp(Layers), {}, false) });
		}
		return Cards;
	}

	/** The style's members a part's settings are (the first of its struct's path, or its own settings). */
	static TArray<FName> StyleMembersOf(const FPart& Part)
	{
		if (Part.Layer != ELayer::Style)
		{
			return {};
		}
		if (!Part.Struct.IsEmpty())
		{
			FString First = Part.Struct;
			Part.Struct.Split(TEXT("."), &First, nullptr);
			return { FName(*First) };
		}
		TArray<FName> Members = Part.Common;
		Members.Append(Part.Advanced);
		return Members;
	}
}

FText DreamWorld::Tuning::CategoryName(ECategory Category)
{
	switch (Category)
	{
	case ECategory::Common: return LOCTEXT("CategoryCommon", "Common");
	case ECategory::Directing: return LOCTEXT("CategoryDirecting", "Directing");
	case ECategory::Moments: return LOCTEXT("CategoryMoments", "Moments");
	case ECategory::Time: return LOCTEXT("CategoryTime", "Time, Sun and Moon");
	case ECategory::Sky: return LOCTEXT("CategorySky", "Sky and Lighting");
	case ECategory::Clouds: return LOCTEXT("CategoryClouds", "Clouds");
	case ECategory::Weather: return LOCTEXT("CategoryWeather", "Weather and Particles");
	case ECategory::Fog: return LOCTEXT("CategoryFog", "Fog and Light Shafts");
	case ECategory::Optics: return LOCTEXT("CategoryOptics", "Atmospheric Optics");
	case ECategory::Lens: return LOCTEXT("CategoryLens", "Lens");
	case ECategory::NightSky: return LOCTEXT("CategoryNightSky", "Night Sky");
	case ECategory::Wind: return LOCTEXT("CategoryWind", "Wind");
	case ECategory::Ground: return LOCTEXT("CategoryGround", "Ground and Water");
	case ECategory::Sound: return LOCTEXT("CategorySound", "Sound");
	case ECategory::Quality: return LOCTEXT("CategoryQuality", "Quality and Performance");
	default: return FText::GetEmpty();
	}
}

FText DreamWorld::Tuning::LayerName(ELayer Layer)
{
	switch (Layer)
	{
	case ELayer::Style: return LOCTEXT("StyleTag", "Style");
	case ELayer::Project: return LOCTEXT("ProjectTag", "Project");
	case ELayer::Level: return LOCTEXT("LevelTag", "Level");
	default: return FText::GetEmpty();
	}
}

FText DreamWorld::Tuning::LayerToolTip(ELayer Layer)
{
	switch (Layer)
	{
	case ELayer::Style: return LOCTEXT("StyleLayerTip", "Saved in the sky's style. Every sky with this style shares these settings, and Dream World Configs do not hold them.");
	case ELayer::Project: return LOCTEXT("ProjectLayerTip", "Project settings: they change the whole project and are written to DefaultGame.ini at once.");
	case ELayer::Level: return LOCTEXT("LevelLayerTip", "Saved on an actor in this level (the Dream Sky, the Dream Weather or the Dream Wind Global), with the level.");
	default: return FText::GetEmpty();
	}
}

bool DreamWorld::Tuning::FVariable::Overrides(float Value) const
{
	switch (Use)
	{
	case EVariableUse::Replaces: return Value >= 0.0f;
	case EVariableUse::Scales: return Value != 1.0f;
	case EVariableUse::Allows: return Value == 0.0f;
	case EVariableUse::Debugs: return Value != 0.0f;
	default: return false;
	}
}

FString DreamWorld::Tuning::FPart::PathOf(FName Property) const
{
	return Struct.IsEmpty() ? Property.ToString() : FString::Printf(TEXT("%s.%s"), *Struct, *Property.ToString());
}

FString DreamWorld::Tuning::FPart::KeyOf(FName Property) const
{
	switch (Layer)
	{
	case ELayer::Project: return FString::Printf(TEXT("%s:%s"), *FPackageName::ObjectPathToObjectName(Settings), *PathOf(Property));
	case ELayer::Level: return FString::Printf(TEXT("%s:%s"), Actor.IsEmpty() ? TEXT("DreamSky") : *FPackageName::ObjectPathToObjectName(Actor), *PathOf(Property));
	default: return PathOf(Property);
	}
}

const UClass* DreamWorld::Tuning::FPart::OwnerClass() const
{
	switch (Layer)
	{
	case ELayer::Style: return UDreamSkyStyle::StaticClass();
	case ELayer::Level: return Actor.IsEmpty() ? ADreamSky::StaticClass() : FindObject<UClass>(FTopLevelAssetPath(Actor));
	case ELayer::Project: return FindObject<UClass>(FTopLevelAssetPath(Settings));
	default: return nullptr;
	}
}

const UStruct* DreamWorld::Tuning::FPart::SettingsStruct() const
{
	const UClass* Owner = OwnerClass();
	if (!Owner || Struct.IsEmpty())
	{
		return Owner;
	}
	const FStructProperty* Member = CastField<FStructProperty>(FindByPath(Owner, Struct));
	return Member ? Member->Struct.Get() : nullptr;
}

TArray<FName> DreamWorld::Tuning::FPart::All() const
{
	TArray<FName> Out = Common;
	Out.Append(Advanced);
	if (bRestAdvanced)
	{
		Out.Append(FindUnsorted(*this));
	}
	return Out;
}

bool DreamWorld::Tuning::FCard::HasOverrides() const
{
	return Parts.ContainsByPredicate([](const FPart& Part) { return Part.bOverrides; });
}

TArray<DreamWorld::Tuning::ELayer> DreamWorld::Tuning::FCard::GetLayers() const
{
	TArray<ELayer> Layers;
	for (const FPart& Part : Parts)
	{
		if (!Part.bOverrides)
		{
			Layers.AddUnique(Part.Layer);
		}
	}
	return Layers;
}

const TArray<DreamWorld::Tuning::FCard>& DreamWorld::Tuning::GetCards()
{
	static const TArray<FCard> Cards = CatalogImpl::MakeCards();
	return Cards;
}

bool DreamWorld::Tuning::IsConnected(ECategory Category)
{
	return Category == ECategory::Moments || GetCards().ContainsByPredicate([Category](const FCard& Card)
	{
		return Card.Category == Category || (Category == ECategory::Directing && Card.IsDirected());
	});
}

bool DreamWorld::Tuning::IsDirecting(const FProperty& Property)
{
	const FStructProperty* AsStruct = CastField<FStructProperty>(&Property);
	return AsStruct && AsStruct->Struct == FDreamSkyDirecting::StaticStruct();
}

bool DreamWorld::Tuning::IsLayerLooks(const FProperty& Property)
{
	const FStructProperty* AsStruct = CastField<FStructProperty>(&Property);
	return AsStruct && AsStruct->Struct == FDreamSkyLayerLooks::StaticStruct();
}

bool DreamWorld::Tuning::IsLayerLook(const FProperty& Property)
{
	const FEnumProperty* AsEnum = CastField<FEnumProperty>(&Property);
	const FByteProperty* AsByte = CastField<FByteProperty>(&Property);
	const UEnum* Enum = AsEnum ? AsEnum->GetEnum() : AsByte ? AsByte->Enum.Get() : nullptr;
	return Enum && Enum == StaticEnum<EDreamSkyLayerLook>();
}

FDreamSkyDirecting* DreamWorld::Tuning::DirectingOf(UDreamSkyStyle& Style, const FCard& Card)
{
	TArray<FProperty*> Chain;
	if (!Card.IsDirected() || !FindByPath(UDreamSkyStyle::StaticClass(), Card.PathOf(Card.Directing), &Chain) || !IsDirecting(*Chain.Last()))
	{
		return nullptr;
	}
	void* Value = &Style;
	for (const FProperty* Member : Chain)
	{
		Value = Member->ContainerPtrToValuePtr<void>(Value);
	}
	return static_cast<FDreamSkyDirecting*>(Value);
}

EDreamSkyDirected DreamWorld::Tuning::EffectOf(const FCard& Card)
{
	// (Found once on a style of its own: the effect a card's directing, turned Artistic, has the style direct so.)
	static TMap<FName, EDreamSkyDirected> Effects;
	static bool bFound = false;
	if (!bFound)
	{
		bFound = true;
		UDreamSkyStyle* Probe = NewObject<UDreamSkyStyle>(GetTransientPackage());
		for (const FCard& Each : GetCards())
		{
			FDreamSkyDirecting* Directing = DirectingOf(*Probe, Each);
			if (!Directing)
			{
				continue;
			}
			const FDreamSkyDirecting Was = *Directing;
			Directing->Mode = EDreamSkyEffectMode::Art;
			for (int32 Index = 0; Index < int32(EDreamSkyDirected::Num); ++Index)
			{
				if (Probe->Directed(EDreamSkyDirected(Index)).Mode == EDreamSkyEffectMode::Art)
				{
					Effects.Add(Each.Member, EDreamSkyDirected(Index));
					break;
				}
			}
			*Directing = Was;
		}
	}
	const EDreamSkyDirected* Found = Effects.Find(Card.Member);
	return Found ? *Found : EDreamSkyDirected::Num;
}

const UScriptStruct* DreamWorld::Tuning::StructOf(const FCard& Card, const UStruct* Style)
{
	if (Card.Parts.IsEmpty() || Card.Parts[0].Struct.IsEmpty())
	{
		return nullptr;
	}
	const FStructProperty* Member = CastField<FStructProperty>(FindByPath(Style, Card.Parts[0].Struct));
	return Member ? Member->Struct.Get() : nullptr;
}

bool DreamWorld::Tuning::IsEditable(const FProperty& Property)
{
	return Property.HasAnyPropertyFlags(CPF_Edit) && !Property.HasAnyPropertyFlags(CPF_EditConst | CPF_Deprecated);
}

FProperty* DreamWorld::Tuning::FindByPath(const UStruct* Owner, const FString& Path, TArray<FProperty*>* Chain)
{
	TArray<FString> Names;
	Path.ParseIntoArray(Names, TEXT("."));
	FProperty* Found = nullptr;
	for (const FString& Name : Names)
	{
		if (!Owner)
		{
			return nullptr;
		}
		Found = Owner->FindPropertyByName(FName(*Name));
		if (!Found)
		{
			return nullptr;
		}
		if (Chain)
		{
			Chain->Add(Found);
		}
		const FStructProperty* AsStruct = CastField<FStructProperty>(Found);
		Owner = AsStruct ? AsStruct->Struct.Get() : nullptr;
	}
	return Found;
}

TArray<FName> DreamWorld::Tuning::FindUnsorted(const FPart& Part)
{
	TArray<FName> Out;
	if (Part.Struct.IsEmpty() || Part.Layer != ELayer::Style)
	{
		return Out;
	}
	if (const UStruct* Struct = Part.SettingsStruct())
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (IsEditable(**It) && !Part.Common.Contains(It->GetFName()) && !Part.Advanced.Contains(It->GetFName()))
			{
				Out.Add(It->GetFName());
			}
		}
	}
	return Out;
}

const TArray<FString>& DreamWorld::Tuning::GetNotOnPanel()
{
	// What the sky is made of, the menu's look, and the tables and render targets the modules make and fill themselves.
	static const TArray<FString> Off = {
		TEXT("DreamSky:Style"), TEXT("DreamSky:SkyMaterial"), TEXT("DreamSky:DomeRadius"), TEXT("DreamSky:CloudLook"), TEXT("DreamSky:PostProcesses"),
		TEXT("DreamSky:ConditionalModifiers"),
		TEXT("DreamWeatherSettings:BuiltInChannels"), TEXT("DreamWeatherSettings:CustomChannels"), TEXT("DreamWeatherSettings:WeatherMapTexture"),
		TEXT("DreamWindSettings:VolumeTexture"), TEXT("DreamWindSettings:VolumeFarTexture"), TEXT("DreamWindSettings:TerrainTexture"),
		TEXT("DreamWindSettings:TerrainNearTexture"), TEXT("DreamWindSettings:TerrainFarTexture"), TEXT("DreamWindSettings:HeightNearTexture"),
		TEXT("DreamWindSettings:HeightFarTexture"),
		TEXT("DreamSurfaceSettings:NearMapTexture"), TEXT("DreamSurfaceSettings:FarMapTexture"), TEXT("DreamSurfaceSettings:NearIceMapTexture"),
		TEXT("DreamSurfaceSettings:FarIceMapTexture"), TEXT("DreamSurfaceSettings:NearHailMapTexture"), TEXT("DreamSurfaceSettings:FarHailMapTexture"),
		TEXT("DreamSurfaceSettings:CoverMapTexture"), TEXT("DreamSurfaceSettings:TrailMapTexture"), TEXT("DreamSurfaceSettings:MaskMapTexture"),
		TEXT("DreamSurfaceSettings:PlantLowTexture"), TEXT("DreamSurfaceSettings:PlantTallTexture"),
		TEXT("DreamWorldSettings:ParameterCollection"),
	};
	return Off;
}

TArray<FString> DreamWorld::Tuning::FindUncovered(TConstArrayView<FCard> Cards)
{
	struct FOwner
	{
		const UClass* Class = nullptr;
		TSet<FString> Shown;
		TSet<FString> Opened;
	};
	TMap<FString, FOwner> Owners;
	for (const FCard& Card : Cards)
	{
		for (const FPart& Part : Card.Parts)
		{
			const UClass* Class = Part.Layer == ELayer::Style ? nullptr : Part.OwnerClass();
			if (!Class)
			{
				continue;
			}
			FOwner& Owner = Owners.FindOrAdd(Class->GetName());
			Owner.Class = Class;
			if (Part.bOverrides)
			{
				Owner.Shown.Add(Part.Struct);
				continue;
			}
			for (const FName& Name : Part.All())
			{
				Owner.Shown.Add(Part.PathOf(Name));
			}
			if (!Part.Struct.IsEmpty())
			{
				Owner.Opened.Add(Part.Struct);
			}
		}
	}

	TArray<FString> Faults;
	for (const TPair<FString, FOwner>& Entry : Owners)
	{
		const FOwner& Owner = Entry.Value;
		auto IsOpened = [&Owner](const FString& Path)
		{
			const FString Prefix = Path + TEXT(".");
			auto Under = [&](const FString& Other) { return Other == Path || Other.StartsWith(Prefix); };
			return Algo::AnyOf(Owner.Opened, Under) || Algo::AnyOf(Owner.Shown, [&](const FString& Other) { return Other.StartsWith(Prefix); });
		};
		TArray<TPair<FString, const UStruct*>> Open = { { FString(), Owner.Class } };
		while (!Open.IsEmpty())
		{
			const TPair<FString, const UStruct*> Next = Open.Pop();
			for (TFieldIterator<FProperty> It(Next.Value); It; ++It)
			{
				const UClass* Declarer = It->GetOwnerClass();
				if (!IsEditable(**It) || (Declarer && !Declarer->GetOutermost()->GetName().StartsWith(TEXT("/Script/Dream"))))
				{
					continue;
				}
				const FString Path = Next.Key.IsEmpty() ? It->GetName() : Next.Key + TEXT(".") + It->GetName();
				const FString Key = Entry.Key + TEXT(":") + Path;
				if (Owner.Shown.Contains(Path) || GetNotOnPanel().Contains(Key))
				{
					continue;
				}
				const FStructProperty* AsStruct = CastField<FStructProperty>(*It);
				if (AsStruct && IsOpened(Path))
				{
					Open.Add({ Path, AsStruct->Struct.Get() });
				}
				else
				{
					Faults.Add(FString::Printf(TEXT("%s is on no card"), *Key));
				}
			}
		}
	}
	Faults.Sort();
	return Faults;
}

TArray<FString> DreamWorld::Tuning::FindFaults(TConstArrayView<FCard> Cards, const UStruct* Style)
{
	using namespace CatalogImpl;
	TArray<FString> Faults;
	TSet<FName> Ids;
	TMap<FName, int32> Members;
	for (const FCard& Card : Cards)
	{
		bool bAlready = false;
		Ids.Add(Card.Member, &bAlready);
		if (bAlready)
		{
			Faults.Add(FString::Printf(TEXT("%s has two cards"), *Card.Member.ToString()));
		}
		if (Card.Parts.IsEmpty())
		{
			Faults.Add(FString::Printf(TEXT("%s has no settings"), *Card.Member.ToString()));
			continue;
		}
		for (const FPart& Part : Card.Parts)
		{
			const UClass* Owner = Part.Layer == ELayer::Style ? Cast<UClass>(Style) : Part.OwnerClass();
			if (!Owner)
			{
				Faults.Add(FString::Printf(TEXT("%s: %s is no settings class"), *Card.Member.ToString(), Part.Actor.IsEmpty() ? *Part.Settings : *Part.Actor));
				continue;
			}
			const UStruct* Struct = Part.Struct.IsEmpty() ? Owner : nullptr;
			if (!Part.Struct.IsEmpty())
			{
				const FStructProperty* Member = CastField<FStructProperty>(FindByPath(Owner, Part.Struct));
				Struct = Member ? Member->Struct.Get() : nullptr;
			}
			if (!Struct)
			{
				Faults.Add(Part.Layer == ELayer::Style ? FString::Printf(TEXT("%s is no struct of the style"), *Part.Struct)
					: FString::Printf(TEXT("%s is no struct of %s"), *Part.Struct, *Owner->GetName()));
				continue;
			}
			for (const FName& Name : StyleMembersOf(Part))
			{
				Members.FindOrAdd(Name)++;
			}
			TSet<FName> Seen;
			TArray<FName> Listed = Part.Common;
			Listed.Append(Part.Advanced);
			for (const FName& Name : Listed)
			{
				const FProperty* Property = Struct->FindPropertyByName(Name);
				if (!Property || !IsEditable(*Property))
				{
					Faults.Add(FString::Printf(TEXT("%s is no setting"), *Part.KeyOf(Name)));
				}
				else if (Part.bOverrides && !FindOverrideSwitch(*Property))
				{
					Faults.Add(FString::Printf(TEXT("%s has no switch of its own"), *Part.KeyOf(Name)));
				}
				bool bTwice = false;
				Seen.Add(Name, &bTwice);
				if (bTwice)
				{
					Faults.Add(FString::Printf(TEXT("%s is on its card twice"), *Part.KeyOf(Name)));
				}
			}
			if (!Part.bRestAdvanced)
			{
				for (const FName& Name : FindUnsorted(Part))
				{
					Faults.Add(FString::Printf(TEXT("%s is not sorted"), *Part.KeyOf(Name)));
				}
			}
		}
		if (!Card.Switch.IsNone())
		{
			const FPart& First = Card.Parts[0];
			const UStruct* Struct = First.Layer == ELayer::Style && First.Struct.IsEmpty() ? Style : nullptr;
			if (!First.Struct.IsEmpty())
			{
				const FStructProperty* Member = CastField<FStructProperty>(FindByPath(First.Layer == ELayer::Style ? Style : First.OwnerClass(), First.Struct));
				Struct = Member ? Member->Struct.Get() : nullptr;
			}
			if (!Struct || !CastField<FBoolProperty>(Struct->FindPropertyByName(Card.Switch)) || !First.Common.Contains(Card.Switch))
			{
				Faults.Add(FString::Printf(TEXT("%s does not turn its effect on, or is not among its common settings"), *Card.PathOf(Card.Switch)));
			}
		}
		if (Card.bLookMenu != Card.Parts.ContainsByPredicate([](const FPart& Part) { return Part.Look.IsSet(); }))
		{
			Faults.Add(FString::Printf(TEXT("%s has a Cloud Look menu only with settings of a look"), *Card.Member.ToString()));
		}
	}
	for (TFieldIterator<FProperty> It(Style); It; ++It)
	{
		if (!IsEditable(**It))
		{
			continue;
		}
		const int32* Count = Members.Find(It->GetFName());
		if (!Count)
		{
			Faults.Add(FString::Printf(TEXT("%s has no card"), *It->GetName()));
		}
		else if (Count && *Count > 1)
		{
			Faults.Add(FString::Printf(TEXT("%s is on two cards"), *It->GetName()));
		}
	}
	return Faults;
}

TArray<FName> DreamWorld::Tuning::FindUnconnected(TConstArrayView<FCard> Cards, const UStruct* Style)
{
	TSet<FName> Connected;
	for (const FCard& Card : Cards)
	{
		for (const FPart& Part : Card.Parts)
		{
			Connected.Append(CatalogImpl::StyleMembersOf(Part));
		}
	}
	TArray<FName> Out;
	for (TFieldIterator<FProperty> It(Style); It; ++It)
	{
		if (IsEditable(**It) && !Connected.Contains(It->GetFName()))
		{
			Out.Add(It->GetFName());
		}
	}
	return Out;
}

const FBoolProperty* DreamWorld::Tuning::FindOverrideSwitch(const FProperty& Value)
{
	const FString& Condition = Value.GetMetaData(TEXT("EditCondition"));
	const UStruct* Owner = Value.GetOwnerStruct();
	const FBoolProperty* Switch = Owner && !Condition.IsEmpty() ? CastField<FBoolProperty>(Owner->FindPropertyByName(FName(*Condition))) : nullptr;
	return Switch && Switch->HasMetaData(TEXT("InlineEditConditionToggle")) ? Switch : nullptr;
}

TArray<DreamWorld::Tuning::FFieldText> DreamWorld::Tuning::GatherFieldTexts(TConstArrayView<FCard> Cards)
{
	static const FString Names = TEXT("UObjectDisplayNames");
	static const FString ToolTips = TEXT("UObjectToolTips");
	static const FName NAME_ToolTip(TEXT("ToolTip"));
	static const FName NAME_Hidden(TEXT("Hidden"));
	auto SourceOf = [](const FText& Text)
	{
		const FString* Source = FTextInspector::GetSourceString(Text);
		return Source ? *Source : Text.ToString();
	};

	TMap<TPair<FString, FString>, FString> Found;
	TSet<const UEnum*> Enums;
	TSet<const UStruct*> Opened;
	TFunction<void(const FProperty&)> AddProperty;
	auto IsOurs = [](const UObject* Type) { return Type && Type->GetOutermost()->GetName().StartsWith(TEXT("/Script/Dream")); };
	// What shows its settings under a row: a struct of ours, the one of each element of an array, an object of ours made in place
	// (of whichever of its classes).
	TFunction<void(const FProperty&)> Open = [&](const FProperty& Property)
	{
		auto OpenType = [&](const UStruct* Type)
		{
			if (!IsOurs(Type) || Opened.Contains(Type))
			{
				return;
			}
			Opened.Add(Type);
			if (Type->IsA<UClass>())
			{
				// (As UField::GetDisplayNameText and GetToolTipText look them up, for the class picker.)
				Found.Add({ Names, Type->GetFullGroupName(false) }, SourceOf(Type->GetDisplayNameText()));
				if (const FString ToolTip = Type->GetMetaData(NAME_ToolTip); !ToolTip.IsEmpty())
				{
					Found.Add({ ToolTips, Type->GetFullGroupName(false) }, ToolTip);
				}
			}
			for (TFieldIterator<FProperty> It(Type); It; ++It)
			{
				if (IsEditable(**It) && IsOurs(It->GetOwnerStruct()))
				{
					AddProperty(**It);
				}
			}
		};
		if (const FStructProperty* AsStruct = CastField<FStructProperty>(&Property))
		{
			OpenType(AsStruct->Struct);
		}
		else if (const FArrayProperty* AsArray = CastField<FArrayProperty>(&Property))
		{
			Open(*AsArray->Inner);
		}
		else if (const FObjectProperty* AsObject = CastField<FObjectProperty>(&Property);
			AsObject && AsObject->PropertyClass && Property.HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance))
		{
			TArray<UClass*> Classes = { AsObject->PropertyClass.Get() };
			GetDerivedClasses(AsObject->PropertyClass, Classes, true);
			for (const UClass* Class : Classes)
			{
				if (!Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_Hidden | CLASS_HideDropDown))
				{
					OpenType(Class);
				}
			}
		}
	};
	AddProperty = [&](const FProperty& Property)
	{
		// (As FField::GetDisplayNameText and GetToolTipText look them up.)
		const FString Key = Property.GetFullGroupName(false);
		Found.Add({ Names, Key }, SourceOf(Property.GetDisplayNameText()));
		if (const FString ToolTip = Property.GetMetaData(NAME_ToolTip); !ToolTip.IsEmpty())
		{
			Found.Add({ ToolTips, Key }, ToolTip);
		}
		Open(Property);
		const FEnumProperty* EnumProperty = CastField<FEnumProperty>(&Property);
		const FByteProperty* ByteProperty = CastField<FByteProperty>(&Property);
		const UEnum* Enum = EnumProperty ? EnumProperty->GetEnum() : ByteProperty ? ByteProperty->Enum.Get() : nullptr;
		if (!Enum || Enums.Contains(Enum))
		{
			return;
		}
		Enums.Add(Enum);
		const int32 Count = Enum->ContainsExistingMax() ? Enum->NumEnums() - 1 : Enum->NumEnums();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Enum->HasMetaData(*NAME_Hidden.ToString(), Index))
			{
				continue;
			}
			// (As UEnum::GetDisplayNameTextByIndex and GetToolTipTextByIndex look them up.)
			const FString ValueKey = Enum->GetFullGroupName(false) + TEXT(".") + Enum->GetNameStringByIndex(Index);
			Found.Add({ Names, ValueKey }, SourceOf(Enum->GetDisplayNameTextByIndex(Index)));
			if (const FString ToolTip = Enum->GetMetaData(*NAME_ToolTip.ToString(), Index); !ToolTip.IsEmpty())
			{
				Found.Add({ ToolTips, ValueKey }, ToolTip);
			}
		}
	};
	for (const FCard& Card : Cards)
	{
		for (const FPart& Part : Card.Parts)
		{
			const UStruct* Struct = Part.SettingsStruct();
			if (!Struct)
			{
				continue;
			}
			for (const FName& Name : Part.All())
			{
				const FProperty* Shown = Struct->FindPropertyByName(Name);
				if (Shown && IsEditable(*Shown))
				{
					AddProperty(*Shown);
				}
			}
		}
	}
	// (And a sky modifier's settings, which are on no card: its details show them, FDreamSkyModifierDetails.)
	for (TFieldIterator<FProperty> It(UDreamSkyModifier::StaticClass()); It; ++It)
	{
		if (IsEditable(**It) && IsOurs(It->GetOwnerStruct()))
		{
			AddProperty(**It);
		}
	}

	// Water actors and interaction components expose their own details and Blueprint calls outside the cards.
	// Only take declared fields. Following component references here would import unrelated settings.
	auto AddWaterField = [&](const auto& Field)
	{
		const FString Key = Field.GetFullGroupName(false);
		Found.Add({ Names, Key }, SourceOf(Field.GetDisplayNameText()));
		if (const FString ToolTip = Field.GetMetaData(NAME_ToolTip); !ToolTip.IsEmpty())
		{
			Found.Add({ ToolTips, Key }, ToolTip);
		}
	};
	const UStruct* const WaterTypes[] = {
		ADreamWaterSurface::StaticClass(), ADreamWaterRiver::StaticClass(), UDreamWaterInteractionComponent::StaticClass(),
		FDreamWaterObstacle::StaticStruct(), FDreamWaterPontoon::StaticStruct(), FDreamWaterSample::StaticStruct(),
		FDreamWaterSection::StaticStruct(), FDreamWaterBedGrid::StaticStruct(), FDreamWaterHydroSample::StaticStruct(),
		UDreamWaterDryVolumeComponent::StaticClass(), UDreamWaterCoastComponent::StaticClass(), ADreamWaterfall::StaticClass(),
		FDreamWaterShorePoint::StaticStruct(), FDreamWaterTidePool::StaticStruct(), FDreamWaterWindShelter::StaticStruct(),
		FDreamWaterShoreDetail::StaticStruct(), FDreamWaterContactRecord::StaticStruct(),
		FDreamWaterCoastSample::StaticStruct(), UDreamWaterSubsystem::StaticClass(), FDreamViewWater::StaticStruct()
	};
	for (const UStruct* Type : WaterTypes)
	{
		AddWaterField(*Type);
		for (TFieldIterator<FProperty> It(Type, EFieldIterationFlags::None); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_NativeAccessSpecifierPublic)
				&& It->HasAnyPropertyFlags(CPF_Edit | CPF_BlueprintVisible | CPF_BlueprintAssignable))
			{
				// Include contact-mode entries in the picker, without traversing referenced actors.
				if (CastField<FEnumProperty>(*It)) { AddProperty(**It); }
				else { AddWaterField(**It); }
			}
		}
		for (TFieldIterator<UFunction> It(Type, EFieldIterationFlags::None); It; ++It)
		{
			if (It->HasAnyFunctionFlags(FUNC_Public) && (It->HasAnyFunctionFlags(FUNC_BlueprintCallable) || It->HasMetaData(TEXT("CallInEditor"))))
			{
				AddWaterField(**It);
			}
		}
	}

	TArray<FFieldText> Out;
	for (const TPair<TPair<FString, FString>, FString>& Entry : Found)
	{
		Out.Add({ Entry.Key.Key, Entry.Key.Value, Entry.Value });
	}
	Out.Sort([](const FFieldText& A, const FFieldText& B)
	{
		const int32 Namespace = A.Namespace.Compare(B.Namespace, ESearchCase::CaseSensitive);
		return Namespace != 0 ? Namespace < 0 : A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
	});
	return Out;
}

#undef LOCTEXT_NAMESPACE
