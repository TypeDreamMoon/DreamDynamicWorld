// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

DREAMSKY_API DECLARE_LOG_CATEGORY_EXTERN(LogDreamSky, Log, All);

/**
 * The sky's vectors in the plugin's shared Material Parameter Collection. The sky material reads the look
 * ones; any material may read the lighting ones (a toon shader's main light, ambient and day phase).
 */
namespace DreamSky::Names
{
	// look of the dome
	inline const FName MPC_Zenith(TEXT("DDW_SkyZenith"));         // rgb, a = the strength of the glow beside the sun (0 = none; its falloff is DDW_SkyGrade3's a: taken, all three)
	inline const FName MPC_Horizon(TEXT("DDW_SkyHorizon"));       // rgb, a = gradient exponent
	inline const FName MPC_Ground(TEXT("DDW_SkyGround"));         // rgb, a = the radius of the glow beside the sun, degrees (0 while there is none)
	inline const FName MPC_SunHalo(TEXT("DDW_SunHalo"));          // rgb, a = halo exponent
	inline const FName MPC_SunDisk(TEXT("DDW_SunDisk"));          // rgb (radiance), a = angular radius, degrees
	inline const FName MPC_MoonDisk(TEXT("DDW_MoonDisk"));        // rgb, a = angular radius, degrees
	inline const FName MPC_MoonHalo(TEXT("DDW_MoonHalo"));        // rgb, a = halo exponent
	inline const FName MPC_Stars(TEXT("DDW_Stars"));              // intensity, density, twinkle, the share of them (dimmest first) hidden
	inline const FName MPC_StarLook(TEXT("DDW_StarLook"));        // the stars' size, twinkle speed, the stylized scatter's dimmest, -
	inline const FName MPC_StarPole(TEXT("DDW_StarPole"));        // xyz the north celestial pole in the world, w 1 = the catalogue's stars (T_DreamStarMap), 0 = the stylized ones
	inline const FName MPC_MoonLook(TEXT("DDW_MoonLook"));        // how soft the moon's terminator, how bright its earthshine at most, how much darker its procedural maria, how much of its face NASA's map is
	inline const FName MPC_Halo(TEXT("DDW_Halo"));                // the 22 degree ring, the sun dogs, the corona (each times how far it shows), the sheet's milkiness
	inline const FName MPC_EarthShadow(TEXT("DDW_EarthShadow"));  // over the style's gradient: rgb the shadow's tint, a its height (sun depressions)
	inline const FName MPC_EarthBelt(TEXT("DDW_EarthBelt"));      // rgb the Belt of Venus's tint, a how strongly both are drawn
	inline const FName MPC_Noctilucent(TEXT("DDW_Noctilucent"));          // brightness (presence, twilight), altitude, band spacing (km), drift (km/s)
	inline const FName MPC_NoctilucentColor(TEXT("DDW_NoctilucentColor")); // rgb, a = the billows' spacing (km)
	inline const FName MPC_Meteors(TEXT("DDW_Meteors"));            // sporadic, shower meteors an hour (as the night shows them), the head's brightness, satellites an hour
	inline const FName MPC_MeteorRadiant(TEXT("DDW_MeteorRadiant"));// xyz the shower's radiant in the world, w the satellites' brightness
	inline const FName MPC_MeteorLook(TEXT("DDW_MeteorLook"));      // rgb the meteors' colour, a their trails' length
	inline const FName MPC_FlatClouds(TEXT("DDW_FlatClouds"));      // the flat clouds: opacity (0 = not drawn), tones (0 smooth), the pattern's scale, the shadow's strength
	inline const FName MPC_CloudClearing(TEXT("DDW_CloudClearing")); // the clouds' clearing round the lights: strength by the sun, by the moon, radius (degrees), falloff exponent
	// The tornadoes' funnel clouds nearest the view (DreamSkyFunnels.h): root x, y, radius at the cloud base, strength x spin;
	// how far it has turned, the ground's height, the lean x, y.
	inline const FName MPC_Funnel[4] = { TEXT("DDW_Funnel0"), TEXT("DDW_Funnel1"), TEXT("DDW_Funnel2"), TEXT("DDW_Funnel3") };
	inline const FName MPC_FunnelShape[4] = { TEXT("DDW_FunnelShape0"), TEXT("DDW_FunnelShape1"), TEXT("DDW_FunnelShape2"), TEXT("DDW_FunnelShape3") };
	inline const FName MPC_FunnelDecay(TEXT("DDW_FunnelDecay"));  // how far each of the four has roped out as it dies (x..w: funnel 0..3)
	inline const FName MPC_Halo2(TEXT("DDW_Halo2"));              // the ring's radius, its width, the corona's first ring, the moon's drawn radius (degrees)
	inline const FName MPC_Iridescence(TEXT("DDW_Iridescence"));  // iridescent clouds: strength (the sun up), -, how far from the sun (degrees), bands a degree
	inline const FName MPC_Halo3(TEXT("DDW_Halo3"));              // the 46 degree halo's brightness, the circumzenithal arc's (each times how far it shows), the 46's fade width, the arc's spread (degrees)
	inline const FName MPC_SunPillar(TEXT("DDW_SunPillar"));      // the sun pillar: brightness (times how far it shows), its height, depth, width (degrees)
	inline const FName MPC_GreenFlash(TEXT("DDW_GreenFlash"));    // the green flash: rgb its green, as bright as the disk on the horizon, times how far it shows (0 none); a how far down the showing part (of its height)
	inline const FName MPC_GreenFlashBase(TEXT("DDW_GreenFlashBase")); // the disk's own colour under it (on the horizon, times how far it shows); a how strongly the top turns green
	inline const FName MPC_FlashColor(TEXT("DDW_FlashColor"));    // the lightning flash's colour in the sky and the clouds (the style's LightningColor); a -
	inline const FName MPC_DiskRefraction(TEXT("DDW_DiskRefraction")); // the sun's disk drawn higher (degrees) and as tall (of its width) by the air's refraction; the moon's
	inline const FName MPC_AuroraShape(TEXT("DDW_AuroraShape"));  // the aurora's ribbons: length, width (km), sharpness; ray spacing (km)
	inline const FName MPC_AuroraShape2(TEXT("DDW_AuroraShape2")); // ray contrast, upward fade, the banded tones' first two levels
	inline const FName MPC_AuroraShape3(TEXT("DDW_AuroraShape3")); // lower edge, top (km), the edge band's brightness, the oval's width (ArcWidths)
	inline const FName MPC_AuroraTones(TEXT("DDW_AuroraTones"));  // the banded aurora's three steps, how soft their edges
	inline const FName MPC_MilkyWay(TEXT("DDW_MilkyWay"));        // rgb its tint times how bright it shows (0 = not drawn), a contrast (a power)
	inline const FName MPC_MilkyWayDust(TEXT("DDW_MilkyWayDust")); // x how dark its dust lanes, y saturation, -, -
	inline const FName MPC_StarEquinox(TEXT("DDW_StarEquinox"));  // xyz the March equinox (0 h, 0 degrees) in the world, w how much brighter a magnitude is (1 = 2.512x)
	inline const FName MPC_Cloud0(TEXT("DDW_Cloud0"));            // coverage, how far the clouds' weather read wanders (cm; 0 none, less than 1000 otherwise never written), scale, bands
	inline const FName MPC_Cloud1(TEXT("DDW_Cloud1"));            // drift x, drift y (in 2.2 km x scale), formation phase 0..1 (DreamSky::CloudFormation), storm cells' clock (DreamSky::StormCellClock)
	inline const FName MPC_CloudShape(TEXT("DDW_CloudShape"));    // the clouds' shape, what the style asks of it (0..1 each; all 0: the shape as it always was): x the evening's cumulus whole from base to top, y a shower's cells as towers of their own heights, z a tower's side heaped, w a deck's top in swells of several sizes
	inline const FName MPC_RainCurtain(TEXT("DDW_RainCurtain"));  // the rain near the view (UDreamSkyStyle::CloudRainCurtains..): x how thick (0: none), y its lean downwind (m per m down), z how far it breaks into curtains, w the world clock (s, wrapped) its streaks fall by
	inline const FName MPC_Cloud2(TEXT("DDW_Cloud2"));            // cumulus grown by the hour (0..1), erosion, detail near the view, 1 + how far a sheet's steep edge is kept low (1..2; less than 1 never written)
	inline const FName MPC_Cloud3(TEXT("DDW_Cloud3"));            // visibility (cm), haze height (cm), high cloud cover, high cloud altitude (cm)
	inline const FName MPC_CloudLit(TEXT("DDW_CloudLit"));        // rgb, a = rim strength
	inline const FName MPC_CloudShadow(TEXT("DDW_CloudShadow"));  // rgb, a = opacity
	inline const FName MPC_CloudLayer(TEXT("DDW_CloudLayer"));    // layer height (cm), darkness at the view, storm darkening, 1 while the sky cloud renderer draws the clouds, 0 while none are drawn
	inline const FName MPC_SkyExtra(TEXT("DDW_SkyExtra"));        // cloud sky tint, cloud sun glow, sun disk share in the sky light, flash gain
	inline const FName MPC_SkyHaze(TEXT("DDW_SkyHaze"));
	// The sky modifiers' change to the weather map's cloud cover and darkness: x = how much of the cover is replaced, y =
	// what replaces it, z, w the same for the darkness (all 0: none).
	inline const FName MPC_SkyModClouds(TEXT("DDW_SkyModClouds"));
	// The aurora: strength (night and presence in; negative: in the stylized looks' banded tones), speed, toward the magnetic pole (x, y); its low and high colours,
	// with how far toward the pole the arc stands (km) and how wide it is (km) in their a.
	inline const FName MPC_Aurora(TEXT("DDW_Aurora"));
	inline const FName MPC_AuroraLow(TEXT("DDW_AuroraLow"));
	inline const FName MPC_AuroraHigh(TEXT("DDW_AuroraHigh"));
	// The night's glow: airglow rgb (the night in), how much of the city's light the clouds' bases catch; a city's
	// light at the horizon rgb (the night and the haze in), how high it climbs (sine of the elevation).
	inline const FName MPC_NightGlow(TEXT("DDW_NightGlow"));
	inline const FName MPC_LightPollution(TEXT("DDW_LightPollution"));
	// The eclipses: how much of the sun the moon covers, the moon's centre on the sun (sun radii, x, y), the corona; how
	// much of the moon the umbra covers, its centre on the moon (moon radii), its radius (moon radii).
	inline const FName MPC_Eclipse(TEXT("DDW_Eclipse"));
	inline const FName MPC_LunarEclipse(TEXT("DDW_LunarEclipse"));          // rgb = height fog colour, a = how much of the dome weather fog hides
	inline const FName MPC_BloodMoon(TEXT("DDW_BloodMoon"));                // rgb = the eclipsed moon's copper in the umbra (the style's BloodMoonColor, taken to the disk); a -
	inline const FName MPC_AfterglowLow(TEXT("DDW_AfterglowLow"));        // rgb = the afterglow band's colour with the sun deep under (the style's Grade.AfterglowLowColor); a = the sine of the sun's elevation it shows from
	inline const FName MPC_AfterglowHigh(TEXT("DDW_AfterglowHigh"));      // rgb = its colour with the sun just under the horizon (Grade.AfterglowHighColor); a = the sine of the elevation it is whole from
	inline const FName MPC_DomeZenith(TEXT("DDW_DomeZenith"));            // the dome as seen in a look of its own (FDreamSkyLayerLooks::Dome): its zenith; a = 1 (0: as the style's)
	inline const FName MPC_DomeHorizon(TEXT("DDW_DomeHorizon"));          // its horizon; a = its share of the style's gradient (SkyGrade2.w for the dome as seen)
	inline const FName MPC_DomeGround(TEXT("DDW_DomeGround"));            // its ground; a -
	inline const FName MPC_LayerLooks(TEXT("DDW_LayerLooks"));            // the layers' own looks as the dome draws them (FDreamSkyLayerLooks): x the sun and the moon, y a painted dome, z reserved (0), w the Milky Way; 0 as ever, 1 toon, 2 painted
	inline const FName MPC_LayerLooksFrom(TEXT("DDW_LayerLooksFrom"));    // the looks the layers dissolve from, as DDW_LayerLooks
	inline const FName MPC_LayerLooksDissolve(TEXT("DDW_LayerDissolve"));  // x how far the looks have dissolved (the share of the pixels in the new), and as they were: y the flat clouds' tones, z the aurora's sign (-1 tones), w 1 the catalogue's stars
	inline const FName MPC_PaintedSky(TEXT("DDW_PaintedSky"));            // a painted dome's painting (FDreamSkyPaintedSky::DomeParameters): how much it takes (0 none), the horizon's row, the turn, the flow's push
	inline const FName MPC_PaintedFlow(TEXT("DDW_PaintedFlow"));          // the painted dome's flow: how fast, the strokes' size (radians)
	inline const FName MPC_PaintedTint(TEXT("DDW_PaintedTint"));          // the painting's tint
	inline const FName MPC_SkyDetail(TEXT("DDW_SkyDetail"));              // the afterglow band's falloff up the sky, the high cloud's streaks' size (1 = as drawn always) and their opacity; -
	inline const FName MPC_StarShape(TEXT("DDW_StarShape"));              // the stylized scatter's cells across the radius, its smallest and largest stars of a cell; the catalogue's brightest star, of a second-magnitude one

	// lighting, for every material
	inline const FName MPC_MainLight(TEXT("DDW_MainLight"));            // direction toward the light, a = illuminance (lux)
	inline const FName MPC_MainLightColor(TEXT("DDW_MainLightColor"));  // rgb, a = 0 sun / 1 moon
	// The main light the clouds and the plugin's own fog are lit by: DDW_MainLight, its sun turned to DDW_AirSunDir while a
	// sky modifier parts the sun's ways (the very same values while it does not).
	inline const FName MPC_AirLight(TEXT("DDW_AirLight"));
	inline const FName MPC_AmbientSky(TEXT("DDW_AmbientSky"));          // rgb (intensity included)
	inline const FName MPC_AmbientEquator(TEXT("DDW_AmbientEquator"));  // rgb
	inline const FName MPC_AmbientGround(TEXT("DDW_AmbientGround"));    // rgb
	inline const FName MPC_DayPhase(TEXT("DDW_DayPhase"));              // day, twilight, night, sun elevation / 90
}

class FDreamSkyModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	/** Waiting for the object system to add the sky's redirects (StartupModule). */
	FDelegateHandle RedirectsHandle;
};
