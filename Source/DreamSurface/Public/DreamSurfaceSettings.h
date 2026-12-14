// Copyright DreamMoon. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DreamSurfaceTypes.h"
#include "DreamSurfaceSettings.generated.h"

/** Project Settings > DreamPlugin > Dream Surface. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Dream Surface"))
class DREAMSURFACE_API UDreamSurfaceSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDreamSurfaceSettings* Get() { return GetDefault<UDreamSurfaceSettings>(); }

	//~ UDeveloperSettings
	virtual FName GetCategoryName() const override { return TEXT("DreamPlugin"); }

	/** Run the surfaces wherever the weather runs. Off: every surface stays dry and clean. */
	UPROPERTY(Config, EditAnywhere, Category = "General")
	bool bEnabled = true;

	/** How fast the weather wets, snows over and dusts a surface, and how fast it recovers. */
	UPROPERTY(Config, EditAnywhere, Category = "Rates", meta = (ShowOnlyInnerProperties))
	FDreamSurfaceRates Rates;

	/**
	 * Game hours of the weather's past a surface remembers: its state is the weather integrated over this long. Longer
	 * keeps deep snow through a long thaw; shorter is cheaper to ask.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Timeline", meta = (ClampMin = "1", ClampMax = "720", Units = "Hours"))
	float MemoryHours = 48.0f;

	/** Game minutes per step of that integral (the weather is taken as holding still over a step). */
	UPROPERTY(Config, EditAnywhere, Category = "Timeline", meta = (ClampMin = "1", ClampMax = "120", Units = "Minutes"))
	float StepMinutes = 15.0f;

	/**
	 * How much grip each thing lying on a surface leaves (SampleContact, GetGripAt): a multiplier on the surface's own,
	 * at full cover.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Grip", meta = (ShowOnlyInnerProperties))
	FDreamSurfaceGrip Grip;

	/** The depth of the deepest snow cover (Snow = 1), cm: what the terrain's displacement and footprints use. */
	UPROPERTY(Config, EditAnywhere, Category = "Snow", meta = (ClampMin = "0", Units = "cm"))
	float MaxSnowDepth = 30.0f;

	/**
	 * The size of the small hollows water gathers in on flat ground, cm: puddles of about this size. The ground's own
	 * lows (from the wind's baked level heights, when the level has them) hold water whatever this is.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "20", UIMax = "1000", Units = "cm"))
	float PuddleScale = 150.0f;

	/** How far around a point the ground's lows are judged, cm: a dip narrower than this holds water. */
	UPROPERTY(Config, EditAnywhere, Category = "Water", meta = (ClampMin = "50", UIMax = "2000", Units = "cm"))
	float LowRadius = 300.0f;

	/**
	 * Snow and dust drift with the wind where they lie (the wind's runtime terrain map): more of them in a lee, behind
	 * walls and rises, less on an exposed ridge; a lee also dries slower and gathers less rime. Off: the weather's wind
	 * everywhere.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Snow")
	bool bWindDrift = true;

	// ---- Surface maps ---------------------------------------------------------------------------

	/**
	 * Draw the surface maps the materials read: the state at every texel around the camera (near, and as far as the
	 * weather map reaches), and the cover map. Off: materials take the view's state everywhere.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps")
	bool bSurfaceMaps = true;

	/** World size of the near map, cm. It moves in eighths of this as the camera does, and integrates afresh each time. */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (ClampMin = "1000", Units = "cm"))
	float NearMapExtent = 12800.0f;

	/** Real seconds between map updates while nothing forces one (a step going by, the map moving, the zones changing). */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (ClampMin = "0", Units = "s"))
	float MapInterval = 0.1f;

	/**
	 * How many frames an integration of a state map is spread over (a slice of the memory's steps a frame, every texel
	 * going on from where the last slice left it, the map showing what it showed until the last is in): an integration
	 * goes over the whole memory at every texel, and done in one frame that frame would stand out. 1: all at once.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (ClampMin = "1", ClampMax = "16"))
	int32 IntegrateSlices = 4;

	/** Real seconds between cover map updates while the near map stays put (shelters may move). */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (ClampMin = "0", Units = "s"))
	float CoverInterval = 0.5f;

	/** How far below the cover a surface fades from open to covered, cm (a soft edge under the eaves). */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (ClampMin = "1", Units = "cm"))
	float CoverSoftness = 50.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath NearMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceNear.RT_DreamSurfaceNear"));

	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath FarMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceFar.RT_DreamSurfaceFar"));

	/** The ice, frost, rime and frozen water beside each state map (RGBA16F, the same size). */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath NearIceMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceNearIce.RT_DreamSurfaceNearIce"));

	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath FarIceMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceFarIce.RT_DreamSurfaceFarIce"));

	/** The hail lying beside each state map (RGBA16F, the same size; x the hail, the rest free). */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath NearHailMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceNearHail.RT_DreamSurfaceNearHail"));

	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath FarHailMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceFarHail.RT_DreamSurfaceFarHail"));

	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath CoverMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceCover.RT_DreamSurfaceCover"));

	// ---- Trails ---------------------------------------------------------------------------------

	/** World size of the trail map (prints in the snow and dust, stirred water) around the camera, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails", meta = (ClampMin = "500", Units = "cm"))
	float TrailExtent = 5120.0f;

	/** Maximum snow prints kept in this world when the trail map moves. Zero disables history. Oldest prints leave first. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails", meta = (ClampMin = "0", ClampMax = "1048576"))
	int32 SnowPrintBudget = 131072;

	/** Preserve snow prints against settling, wind and fresh snowfall. Melting and flooding still erase them. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails")
	bool bKeepSnowPrintsUntilThaw = false;

	/** Game hours a heavy snowfall takes to fill a print in. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails", meta = (ClampMin = "0.01", Units = "Hours"))
	float PrintFillHours = 1.0f;

	/** Game hours a full wind takes to blow a print away. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails", meta = (ClampMin = "0.01", Units = "Hours"))
	float PrintWindHours = 4.0f;

	/** Game hours a print takes to fade by itself (it settles). */
	UPROPERTY(Config, EditAnywhere, Category = "Trails", meta = (ClampMin = "0.01", Units = "Hours"))
	float PrintFadeHours = 48.0f;

	/** Real seconds the water stirred by a step takes to settle. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails", meta = (ClampMin = "0.05", Units = "s"))
	float RippleSeconds = 1.2f;

	/** How fast a wave runs over a puddle, cm a second (shallow water: a few tens). */
	UPROPERTY(Config, EditAnywhere, Category = "Trails|Water", meta = (ClampMin = "1", UIMax = "200", Units = "cm/s"))
	float WaveSpeed = 40.0f;

	/** Real seconds a wave in a puddle takes to die away. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails|Water", meta = (ClampMin = "0.05", Units = "s"))
	float WaveSeconds = 1.2f;

	/** Real seconds the water pushed away by a step takes to flow back level. */
	UPROPERTY(Config, EditAnywhere, Category = "Trails|Water", meta = (ClampMin = "0.05", Units = "s"))
	float FlowBackSeconds = 1.5f;

	UPROPERTY(Config, EditAnywhere, Category = "Trails", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath TrailMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceTrails.RT_DreamSurfaceTrails"));

	/** Update the local low and tall spring fields. Enable when using MF_DreamPlantMotion on your own meshes.
	 * A Dream Plant Patch requests them for its lifetime. Low surface quality always uses wind alone. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants")
	bool bPlantInteraction = false;

	/** After this many seconds a pressed patch retains about 37 percent of its lay. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0.1", ClampMax = "600", Units = "s"))
	float PlantRecovery = 3.5f;

	/** Extra reach around a foot or body for low vegetation, in cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0", ClampMax = "150", Units = "cm"))
	float PlantPressReach = 15.0f;

	/** Extra space held open by a stationary body in tall vegetation. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0", ClampMax = "200", Units = "cm"))
	float PlantPartReach = 36.0f;

	/** Part thin ground mist at footfalls, then let it drift back. Zero leaves the fog untouched. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0", ClampMax = "1"))
	float PlantMistResponse = 1.0f;

	/** How strongly a wave tilts unfrozen waterside plants. Zero keeps the surface ripple alone. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0", ClampMax = "2"))
	float PlantWaveResponse = 1.0f;

	/** Extra lay from strong outward wind impulses, in addition to the air velocity. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0", ClampMax = "2"))
	float PlantBlastResponse = 1.0f;

	/** Follow ground under the viewing focus. Turn off and set the layer explicitly for a deck or an indoor garden. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants")
	bool bFollowPlantGround = true;

	/** World Z of the active root layer in centimetres when the ground is set by hand. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (EditCondition = "!bFollowPlantGround", Units = "cm"))
	float PlantGroundZ = 0.0f;

	/** Maximum height difference between a root or foot and the active layer. One level at a time. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "1", ClampMax = "500", Units = "cm"))
	float PlantHeightRange = 75.0f;

	/** Angular frequency of the low spring in radians per second. A higher value bends and returns the grass faster. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "1", ClampMax = "60"))
	float PlantLowFrequency = 21.0f;

	/** Angular frequency of the tall spring in radians per second. A higher value parts and returns the stems faster. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "1", ClampMax = "60"))
	float PlantTallFrequency = 8.6f;

	/** Damping ratio for low vegetation. A higher value reduces the bounce as the grass springs back. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0.05", ClampMax = "0.99"))
	float PlantLowDamping = 0.345f;

	/** Damping ratio for tall vegetation. A higher value settles swaying stems sooner. */
	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (ClampMin = "0.05", ClampMax = "0.99"))
	float PlantTallDamping = 0.224f;

	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath PlantLowTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamPlantLow.RT_DreamPlantLow"));

	UPROPERTY(Config, EditAnywhere, Category = "Plants", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath PlantTallTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamPlantTall.RT_DreamPlantTall"));

	/** Glass and ice in the sun throw caustics in colour (a Dream Caustic Caster on the piece's actor). */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics")
	bool bGlassCaustics = true;

	/** How many casters are drawn at once: the nearest the view in the sun. */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "0", UIMax = "16"))
	int32 CausticMaxCasters = 4;

	/** The size of each caster's pictures and caustic map, texels a side. */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "32", ClampMax = "1024"))
	int32 CausticResolution = 256;

	/** How far from the view a caster is drawn, cm. */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "100", Units = "cm"))
	float CausticMaxDistance = 3000.0f;

	/**
	 * How wide the square under a piece the light may land on is, in the piece's widths, at the least: it widens with how
	 * far along the sun's way the scene under it lies (a low sun's light, bent, lands far off), by CausticReach.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "1", UIMax = "8"))
	float CausticFootprint = 3.0f;

	/**
	 * How much wider the square grows per cm the scene under the piece lies from it along the sun's way (on each side
	 * half of it: 0.6 takes light bent up to some 17 degrees off the sun's way).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "0", UIMax = "2"))
	float CausticReach = 0.6f;

	/** The widest the square grows to, cm (its 256 texels spread over it: wider, coarser). */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "50", Units = "cm"))
	float CausticMaxWidth = 1200.0f;

	/**
	 * How light the surface the caustics land on is taken to be (its albedo, 0..1): the decal adds its light as on a
	 * surface this light (a decal cannot read the surface's own colour). 0.3 is a middling ground, as it physically is;
	 * set it higher and the caustics on a pale plinth or a light floor are brighter -- in a low sun's light, too, where
	 * they otherwise read as a faint patch in the shade.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "0", ClampMax = "1"))
	float CausticSurfaceAlbedo = 0.3f;

	/** How far along the sun's way under a piece its light may land, cm (a low sun throws it far). */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "100", Units = "cm"))
	float CausticDepthRange = 2000.0f;

	/** Real seconds after which a still caster's pictures are taken again (what lies under it may have moved). */
	UPROPERTY(Config, EditAnywhere, Category = "Glass Caustics", meta = (ClampMin = "0.05", Units = "s"))
	float CausticRefreshSeconds = 1.0f;

	/** The mask brushes' map beside the cover: per texel the multipliers of wet, water, snow and dust (RGBA16F). */
	UPROPERTY(Config, EditAnywhere, Category = "Surface Maps", meta = (AllowedClasses = "/Script/Engine.TextureRenderTarget2D"))
	FSoftObjectPath MaskMapTexture = FSoftObjectPath(TEXT("/DreamDynamicWorld/Surface/RT_DreamSurfaceMask.RT_DreamSurfaceMask"));
};
