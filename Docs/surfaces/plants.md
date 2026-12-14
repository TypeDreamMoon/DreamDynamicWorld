---
title: Interactive plants
description: Bend grass and reeds at their roots, feed contacts to the springs and connect your own meshes.
---

## Try a patch

Place **Dream Plant Patch** on a flat surface in a game world. For a quick look in
`Lvl_DreamWindFieldTest`, move near X = 7600, Y = 7200. Run each command separately.
Pause after the walk to see the grass rise.

```text
DreamSurface.PlantPatch 7600 7200 0
DreamSurface.Walk 7220 7200 7920 7200 35
DreamSurface.PlantPatch off
```

The arguments after X, Y and Z are the toon palette (0), shadows (1) and grass density (1).
`off` removes the temporary patch. Existing levels and their wind demonstration fields stay as authored.
The patch uses one instanced component each for grass, ferns, reeds, shrubs and fallen leaves.
Change the seed to change the layout. Density affects grass alone. Motion Distance, in cm, limits
world position offset (WPO) on the components. The default is 5,500.

A registered patch requests the fields. For your own vegetation, enable **Plant Interaction** in
**Project Settings ▸ Dream Surface ▸ Plants**, or call `RequestPlantMotion(this, true)` on
`UDreamSurfaceSubsystem` and release it with the same object and `false`. The object must belong
to this world. The default console setting, `r.DreamSurface.Plants -1`, honours these requests.
`1` forces a request, `0` leaves only analytic wind. Low surface quality (`r.DreamSurface.Quality 0`)
always skips the fields. A dedicated server runs no plant compute pass.

In the **Dream World Panel ▸ Ground and Water ▸ Interactive Plants**, adjust recovery and the two
contact ranges. Expand the advanced settings for the three environmental responses, the ground layer,
and each spring's frequency and damping. These are project settings. A registered patch still requests
the fields when Plant Interaction is off. Use `r.DreamSurface.Plants 0` to preview wind alone.

## Report each contact once

* Attach **Dream Surface Interaction** to a foot or wheel. The component handles [prints](interaction.md).
  Between prints a stationary foot keeps the plants apart without repeating a sound, splash or kick.
* From C++, send each step to `ReportStep` with position in world cm, velocity in cm/s, radius in cm,
  strength (0–1), the snow and dust flag, the puddles flag and an optional wheel flag. An existing
  `Stamp` call also reaches the plants, with zero travel velocity. Use one entry point per step.
* The [interface](../world/interface.md) accepts a batch via `PushDisturbances`. It sorts inputs within
  51.2 m of the focus, nearest first. Ground prints and plant contacts each have room for 256 per frame.
  A full ground list leaves room for plants. Velocity supplies the direction and a wheel sweeps back along its travel.
* Use `PushPlantCapsule` every frame for each part of a body. Its two centres are in world cm.
  Set `bGrounded` only when the first centre is a foot on the selected floor. A held capsule emits no
  print or `OnPlantStep` event. For a fall, use short segments for the limbs and torso.

```cpp
#include "DreamSurfaceSubsystem.h"

void ApplyFoot(UDreamSurfaceSubsystem& Surface, FVector Sole, FVector Knee, FVector Velocity, bool bLanded)
{
    if (bLanded)
    {
        Surface.ReportStep(Sole, Velocity, 15.f, 1.f, true, true);
    }
    else
    {
        Surface.PushPlantCapsule(Sole, Knee, Velocity, 15.f, 1.f, true);
    }
}
```

## Wire a mesh

Open `/DreamDynamicWorld/Surface/M_DreamPlant` for the material graph. Its motion comes from
`/DreamDynamicWorld/Surface/MF_DreamPlantMotion` in **Dream Dynamic World ▸ Plants**.
Use the pre-deformation vertex and root positions in the same absolute world space.

| Function input | How to supply it |
| --- | --- |
| `RootWS` | Transform the pivot from **Instance** to **World** for a single plant. A component centre can be shared by thousands of instances. |
| `VertexWS`, `NormalWS` | Absolute world position before material offsets and vertex normal in world space. |
| `Height` | Height in cm after instance scaling. Transform the root and a point one plant height above it and measure their separation. |
| `Tall`, `Press` | Grass uses 0, 0. A fern uses 0, 0.92 to spread its fronds. Reeds and shrubs use 1, 0. |
| `Response`, `MaxDegrees` | Bend multiplier and angle limit. The defaults are 1 and 86°. The demo shrubs use 0.74. |
| `Flutter`, `Bands` | Tip detail and number of tilt steps. Zero bands gives continuous motion, independent of the toon palette. |

Connect `Offset` to **World Position Offset**. Pass `BentNormalWS` through a **Vertex Interpolator**,
normalize it and connect it to **Normal** with **Tangent Space Normal** disabled. The function
rotates the arm from root to vertex and its normal together. The tip lags the base and receives a
local sample. A pressed plant responds less to wind. Keep the material's **Max World Position Offset
Displacement** large enough for the tallest scaled tip. Excess displacement clips and can break the
shape. The reference parent allows 260 cm and `MI_DreamPlantLow` allows 108 cm for grass and ferns at patch scales up to 1.

For a cluster, put each blade's local root X and Y in **UV1** in cm, identical on all its vertices,
with the base at local Z = 0. Set `ClusterRoots` to 1. Keep UV1 out of lightmap generation and disable
Nanite UV interpolation for these coordinates. Without root data leave `ClusterRoots` at 0 and set
`PlantHeight` to the unscaled mesh height. The whole cluster then uses its instance pivot.
The reference models use vertex colour, an upright local Z axis and heights of 40, 54, 120 and 78 cm
for grass, ferns, reeds and shrubs respectively.

## Tune the motion

The two underdamped springs share one compute pass. Low plants keep a flattened direction,
resist sudden reversal and rise gradually. Tall plants part around a body and swing past centre after it leaves.
The strongest current contact wins per field and cell. **Plant Recovery** is the decay time constant
of the low field (3.5 real seconds). The default low and tall angular frequencies are 21 and 8.6 rad/s,
with damping ratios 0.345 and 0.224. **Plant Press Reach** and **Plant Part Reach** add 15 and 36 cm.

* A wind burst adds a radial push. Set **Plant Blast Response** to zero to keep the wind alone.
* A step can kick up to eight loose leaves. The patch simulates at most 48 airborne leaves. They return
  to its flat bed. Set **Litter Count** to zero to omit them.
* **Plant Wave Response** couples moving puddles to nearby roots via the slope in the [trail map](interaction.md).
  It needs surface maps, liquid water and a ripple. A puddle stamp of strength zero can stir the water
  without direct plant pressure. Dry ground and fully frozen water contribute no wave motion.
* **Plant Mist Response** opens a brief clearing in ground mist at up to four recent steps.
  The pooled fog stays intact. Each response can be turned down to zero independently.

## Coverage and limits

One 64 m square follows the view focus, 512 × 512 cells at 12.5 cm. The rolling history reuses
overlapping cells and clears newly exposed strips. Teleporting beyond the square discards the history.
Each RGBA16F target (`RT_DreamPlantLow`, `RT_DreamPlantTall`) has 512 × 1,024 texels.
Its upper half stores current XY tilt in radians and XY angular velocity in rad/s. Its lower half
stores the previous pose at the same address for **Previous Frame Switch**. The two textures total
8 MiB. The persistent buffer adds 6 MiB, including the full precision flattening state. Check WPO
velocity in the **Velocity** buffer and profile shadows separately when increasing density.

Only one height layer is active. By default it follows terrain under the focus. For a raised floor,
disable **Follow Plant Ground** and set **Plant Ground Z**. **Plant Height Range** defaults to 75 cm.
Roots outside the layer or the square use analytic wind within the WPO distance. A bridge and
the plants beneath it cannot retain two independent tracks at the same XY. The fields are local
visual state. They do not replicate or feed back into gameplay queries.

The supplied assets are ready to use. To regenerate them, see [setup](../getting-started/setup.md).
