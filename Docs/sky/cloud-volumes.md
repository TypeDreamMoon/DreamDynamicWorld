---
title: "Cloud volumes"
description: "Place a local cloud from a seed, primitives or a mesh. Choose a look, fly through it and carve tunnels."
---

A **cloud volume** (`ADreamCloudVolume`) is a cloud you can place, rotate and scale in a level. Choose a procedural
shape, build one from primitives or use a mesh. You can fly inside it. Characters and aircraft can carve tunnels
through it that fill in over time.

It suits **nearby clouds with clear boundaries**: hero clouds (shaped clouds such as whales or castles), low clouds you can fly through, clouds on mountain slopes, and clouds in front of buildings. Large cloud layers several kilometers across and cumulonimbus belong to the sky (the clouds of `ADreamSky`); see "Limitations" at the end of this page.

| | |
| :-- | :-- |
| Actor | `ADreamCloudVolume` (root component `UDreamCloudVolumeComponent`) |
| Carver component | `UDreamCloudCarverComponent` |
| Module | `DreamCloud` (Runtime) |
| Material | `/DreamDynamicWorld/Cloud/M_DreamCloudVolume` |
| Test level | `/DreamDynamicWorld/Cloud/Maps/Lvl_DreamCloudVolumeTest` |
| Console prefix | `DreamCloud.` |

## Quick start

1. Place a **Dream Cloud Volume** in the level. By default it is a spherical cloud with a radius of 5 meters.
2. Under **Cloud ▸ Shape**, choose **Procedural** for a seeded formation, **Primitives** for spheres, boxes and capsules,
   or **Mesh** for a static mesh.
3. Under **Cloud ▸ Appearance**, choose **Realistic**, **Toon** or **Painted**.
4. Drag and scale to see the result. The volume rebakes only when you change the shape; moving, rotating, and scaling do not trigger a rebake.

The level must contain `ADreamSky`: the cloud volume reads its sun, sky light, and toon tint from the plugin's shared parameter collection (`MPC_DreamDynamicWorld`), using the same lights as the sky clouds.

## Shape

The shape is first baked into a **signed distance field**: a box enclosing the shape is split into cubic cells, and each cell stores the distance to the shape surface (negative inside). The material marches along the view ray inside this box: far from the cloud it skips ahead in large steps based on distance, and near the cloud it switches to fine steps.

### Procedural shapes

In **Cloud ▸ Shape**, set `ShapeSource` to **Procedural** and choose a `Formation`. This shapes one local volume.
The [sky clouds](clouds.md) and the weather stay as they are. You can use any of the three looks with each shape.

- **Cumulus** has a broad base and rounded, rising crowns.
- **Lenticular** stacks three tilted lenses with gaps between their centres.
- **Supercell** has a low wall, curling shelves and an anvil that extends along local +X. Rotate the actor to aim the anvil.

To preview all three side by side, start play with a clear view of the horizon. Keep the camera still and enter
each command separately. The offsets after `@` are forward, right and up in cm, using only the camera's yaw.

```text
DreamCloud.Spawn realistic cumulus @12000 -5000 2100 4000 42
DreamCloud.Spawn realistic lenticular @12000 0 2100 4000 42
DreamCloud.Spawn realistic supercell @12000 5000 2100 4000 42
```

The last two numbers are `FormationSize` (default 4000 cm) and `ShapeSeed` (default 42). Size is the nominal span
before the component scale, clamped to 100–100000 cm. Change the integer seed to vary the outline. The same shape,
seed, size and bake settings reproduce the same field on load. Material noise still moves with `NoiseDrift`.

**In Blueprint**, call `GetCloud()` on the actor, then `SetFormation(InFormation, InSeed, InSize)` on the component.
This selects **Procedural**, keeps the current `Look` and returns whether the operation succeeded. Give it a finite,
positive size. If you omit the size it uses 4000 cm.

**Automatic appearance** is on by default. With `bAutoFormationAppearance` enabled, `NoiseErosion`, `NoiseScale`,
`EdgeSoftness` and `Extinction` adapt to the formation and size only where the value equals the native component
default. The stored values stay intact. A different value set in the level or Blueprint takes precedence, even
`NoiseErosion = 0`. Call `SetAutoFormationAppearance(false)` to use all four stored values literally.

**To keep carved tunnels**, reuse the current field. Calling `SetFormation` with unchanged inputs and bake settings
keeps the holes, as do actor scaling and toggling automatic appearance. Changing the formation, seed, nominal size
or bake settings requires a fresh field. Every successful `Rebake()` clears the carving, even if called manually
with the same settings.

### Primitives

`Primitives` is an array of `FDreamCloudPrimitiveShape`:

| Field | Meaning |
| :-- | :-- |
| `Type` | `Sphere` sphere, `Box` rounded box, `Capsule` capsule |
| `Transform` | Position and orientation within the component (scale has no effect; size comes from `Size`) |
| `Size` | Sphere: X = radius; box: the three half-extents; capsule: X = radius, Z = half length of the middle section (cm) |
| `Rounding` | Corner rounding of the box (cm) |
| `bSubtract` | Subtract it from the other primitives (tunnels, holes) |

`PrimitiveBlend` (cm) is how smoothly primitives blend at their seams; 0 gives a hard union. Subtracted primitives use the same smoothing. Primitive fields are baked at load time (a few milliseconds) and are not saved into the level.

### Mesh

`ShapeMesh` assigns a static mesh, interpreted in the component's local space.

- **Closed meshes work best**; for non-closed meshes, inside and outside are decided by ray votes along three axes, which works in most cases.
- A **merged mesh** (several closed parts intersecting each other) computes the distance per part and then takes the union, so faces where parts intersect leave no seams in the cloud. With more than 16 parts the mesh is evaluated as a whole, and each part is oriented consistently by the volume it encloses.
- A mesh field is **saved into the level**: one byte per cell (a precision of one sixteenth of a cell, truncated beyond 8 cells from the surface), then compressed. A 64³ box cloud takes less than 2 KB.
- In the **editor**, the field rebakes automatically after the mesh is reimported. **In game**, it is baked only when the level has no field, and in that case the mesh must have **Allow CPU Access** enabled, otherwise the triangles cannot be read.

### Bake settings

| Property | Default | Description |
| :-- | :-- | :-- |
| `Resolution` | 96 | Number of cells along the longest side of the box (16-256); higher values are finer but bake more slowly and use more memory |
| `Padding` | 0.15 | Space left around the shape, as a fraction of the shape's longest side; cloud inflation (`Inflate`) and noise only take effect within this range |

`Field` shows the baked cell count, centre and size in advanced display. If you edit shape properties directly,
call `Rebake()` when `NeedsBake()` returns true. `SetFormation` already does this. For manual appearance edits
alone, call `UpdateCloudMaterial()`.

## Look

| Look | Rendering |
| :-- | :-- |
| **Realistic** | Integrated as a participating medium: self-shadowing as sunlight passes through the cloud, forward and backward scattering lobes plus a multiple-scattering approximation, and sky light that falls off from top to bottom. When backlit, thin edges glow while the shaded side and the bottom darken |
| **Toon** | Finds and refines the cloud surface, takes normals at the lobe scale, and paints it in three tones - light, mid and dark - with smooth tone boundaries that follow the bumps; the silhouette is antialiased by how close the ray passes to the surface. When the camera is inside the cloud, the surrounding cloud renders as fog, and after breaking out it goes on to draw the next surface layer (for example a tunnel wall) |
| **Painted** | A denser volume than Realistic: the light passing through the cloud and the height act as brightness, colored with the toon three-tone palette, and thin backlit edges get a silver rim |

Toon and Painted use the cloud tints of the sky style (`CloudLit` light, `CloudShadow` dark, with the mid tone between them); Realistic uses the colors of the main light and the sky light.

| Property | Default | Description |
| :-- | :-- | :-- |
| `Look` | Realistic | Look |
| `Inflate` | 0 | How far the cloud extends outward beyond the shape surface (cm; negative shrinks inward) |
| `EdgeSoftness` | 50 | How far inward from the surface the density rises to full (cm); a large value makes the edges look like smoke |
| `Extinction` | 1.5 | Extinction per meter at full density (Realistic, Painted). Real cumulus is about 0.04-0.2, but clouds tens of meters across need a larger value to clump |
| `SunStrength` | 2.0 | Multiplier for sunlight |
| `AmbientStrength` | 1.0 | Multiplier for sky light |
| `LitTint` / `ShadeTint` | White | Tint of the lit and shaded sides |
| `LobeScale` | 200 | Toon: size of the lobes the tones follow (cm) |
| `ToneSoftness` | 0.03 | Toon: softness of the tone boundaries |

## Noise

The cloud edge is eroded into bumps by 3D noise (the same `T_DreamCloudNoise` used by the sky clouds). The noise only eats into the cloud and never adds to it. Noise size is measured in world centimeters, so when a cloud is scaled up the bumps keep their size and simply become more numerous.

| Property | Default | Description |
| :-- | :-- | :-- |
| `NoiseScale` | 1500 | Size of one noise cell (cm); the finest bumps are about one eighth of it. Within 40 m of the camera, an extra layer of one quarter size adds detail |
| `NoiseErosion` | 250 | How deep the noise eats into the cloud (cm); 0 gives the smooth surface of the shape itself |
| `NoiseDrift` | (20, 0, 5) | Speed at which the noise drifts through the cloud (cm/s, component space), so the cloud churns in place |

## Lighting

Each cloud volume has a **transmittance map**: a small 3D grid over the box that stores the transmittance from each cell toward the main light (sun or moon), drawn by a compute shader. Every material sample reads this map directly instead of stepping toward the light. It is redrawn when:

- the light rotates by `LightUpdateAngle` inside the cloud (1° by default);
- the cloud rotates;
- the extinction, `Inflate`, `EdgeSoftness` or noise parameters change;
- the noise drift exceeds half a cell;
- carving changes, at most 10 times per second.

The transmittance map contains only the low-frequency part of the noise; bump-level detail is averaged out. `DreamCloud.UseLightMap 0` switches to taking several samples toward the light per sample, for comparison.

## Carving

Attach a **`UDreamCloudCarverComponent`** to characters, aircraft, or ships: each frame it carves the capsule swept from the previous frame to the current one out of any cloud volume it passes through, with noisy walls. After someone walks through, the hole holds for a while and then slowly grows back.

| Carver component property | Default | Description |
| :-- | :-- | :-- |
| `Radius` | 200 | Radius of the carved tunnel (cm) |
| `Strength` | 1 | How cleanly it carves (1 = fully hollowed out) |
| `bCarving` | On | Turn off to stop carving |

| Cloud volume property | Default | Description |
| :-- | :-- | :-- |
| `bCarvable` | On | Whether this cloud can be carved |
| `HoldTime` | 2 | How long the tunnel holds after the carver leaves (seconds) |
| `RefillTime` | 8 | How long it then takes to grow back (seconds) |
| `HoleEdgeNoise` | 0.35 | How rough the hole walls are; 0 gives a smooth tube |
| `HoleResolution` | 48 | Number of cells of the carving grid along the box's longest side |

You can also call these directly from code: `Carve(Start, End, Radius, Strength)` carves a capsule, `GetCarving(Point)` queries how much a point has been carved out (0-1), `ClearCarving()` closes all holes immediately. The transmittance map updates with carving, so light shines into the tunnel.

## Quality

| | |
| :-- | :-- |
| `DreamCloud.Quality` | 0 Low (step scale 2x, transmittance map 16 cells); 1 Medium; 2 High (default, 32 cells); 3 Ultra (step scale 0.7x, 48 cells) |
| `StepScale` | Fine step scale multiplier for a single cloud volume (1 means half a cell) |
| Automatic | The more of the screen the cloud covers, the longer the steps, up to 1.75x |

## Console commands

| Command | Effect |
| :-- | :-- |
| `DreamCloud.Spawn <realistic\|toon\|painted> <sphere\|box\|blob\|cube\|spheremesh\|cumulus\|lenticular\|supercell\|/Path/To.Mesh> <x> <y> <z> [size cm] [seed]` | Spawns a cloud at world coordinates or `@<forward> <right> <up>`. Only procedural shapes use the seed. Other shapes default to 1000 cm |
| `DreamCloud.Set <property> <value> [name or label filter]` | Changes one property of all cloud volumes (or of those whose actor name or label contains the filter) the way the editor does; the shape is rebaked if it changes |
| `DreamCloud.CarveView <radius cm>` | Makes the camera carve through the clouds it passes, 0 stops it |
| `DreamCloud.Clear` | Deletes all cloud volumes in the world |
| `DreamCloud.Dump` | Prints the field, draw box, material parameters, lighting and carving state of each cloud volume |
| `DreamCloud.Quality <0–3>` | Quality level |
| `DreamCloud.UseLightMap <0–4>` | 1 reads the transmittance map (default); 0 samples toward the light for comparison; 2, 3 and 4 are debug views (stepping intervals; toon surface hit position; steps used by toon stepping, whether it reached the end, whether it hit) |

## Test level

`UnrealEditor-Cmd.exe <project> -run=DreamDynamicWorldSetup -CloudTestMap [-Force]` generates a test level (one is already included in the plugin). The camera sits at the origin facing +X:

| Direction | Contents |
| :-- | :-- |
| Front | The three looks side by side; a pillar is inserted into the realistic cloud to show soft blending |
| Right | One cloud each of a box, a sphere and a merged mesh (`SM_DreamCloudSculpt`) |
| Back | A toon cloud with a tunnel, next to a realistic cloud you can fly through to carve holes in |
| High up on the left | A painted castle |

## Limitations

- **Full-screen cost**: every pixel must be stepped. Measured at 1920x1080 (engine translucent internal resolution 1400x788):

  | Scene | Realistic | Toon | Painted |
  | :-- | :-- | :-- | :-- |
  | Camera inside the cloud | about 0.25 ms | about 0.32 ms | — |
  | One cloud covering about 60% of the screen | about 0.6 ms | about 0.4 ms | about 0.5 ms |
  | Covering about a quarter of the screen | about 0.44 ms | about 0.36 ms | — |

  Costs add up when many clouds fill the screen at once.
- **Not visible in sky light capture or reflections**: cloud volumes are translucent objects, so they are not included in sky light capture and do not appear in reflection captures.
- **Leave large clouds to the sky**: use the clouds of `ADreamSky` for cloud layers and cumulonimbus several kilometers across and larger. A 100 km box makes the steps coarser, and sky light does not see it.
- **Non-uniform scale is approximate**: noise, edge and puff sizes are converted from the average of the scale on the three axes.
- **The transmittance map has no puff-level detail**: self-shadowing within a cloud only resolves the low-frequency level of the noise, and puffs do not occlude each other.
- **When several cloud volumes overlap**, they are sorted as a whole like translucent objects, so overlapping parts may be in the wrong order.
