---
title: Indoors, rooms and portals
description: The view probe, and rooms with doors and windows for the light, the sound, the weather and the wind.
---

## Indoors

The clock probes the view (`GetViewOcclusion`): rings of rays around the camera, a few a frame, a
full round every 0.35 s, tell how enclosed it is (*Interior*), whether a roof is overhead (*Overhead*) and which
sides are closed. Indoors the sky lifts the exposure (`InteriorExposureLift`, 2.5 EV: a room lit only through its
door and windows, with little bounced light, is still dark at 1) and raises the sky light (`InteriorSkyLightScale`,
2.5): with Lumen the sky light is occluded, so what the doors and windows let in brightens and the corners stay dark.
Without Lumen nothing bounces in; `bInteriorFill` (off by default) then adds a weak fill that ignores occlusion
(`InteriorFill` of the outdoor sky light, and as much on the shared ambient gradient). Neither lights a room with
small windows by itself: place lights in it, as a level would anyway. The height fog starts `InteriorFogStart` (15 m)
further off indoors, so a rain's or a fog bank's thickened fog does not fill the room (lifted by the exposure, it was a
grey haze) while the land outside the doors and windows keeps its fog. The sun and moon can be scaled indoors too;
`DDW_Interior` carries how far the view is indoors to materials. Settings (channel, reach, round length, smoothing)
in *Project Settings ▸ Dream Dynamic World ▸ View Probe*.

## Rooms, doors and windows

The rays guess; a level can say. A **Dream Interior** (`UDreamInteriorComponent`, or the
`ADreamInterior` actor: a box round a room, to the inside of its walls) and its **Dream Portals** (`UDreamPortalComponent`
/ `ADreamPortal`: a door or window, `Width` x `Height` in the component's YZ plane, +X out of the room, `Depth` through
the wall; it belongs to the room whose box it stands in or against):

* **The view** inside a room is indoors under a roof, every side closed but where its doors and windows are open --
  each by how much of the view it fills (`Openness` times its apparent size), a skylight (+X up) opening the roof -- and
  `FDreamViewOcclusion::Opening` points toward them. It takes over from the rays over the room's `FadeDistance` (80 cm)
  inside its faces, so a doorway is a fade; outside every room the rays decide as before.
* **The sound** of the outdoors (rain, wind, thunder) comes from the openings: panned toward `Opening`, louder and less
  muffled the more of them is open.
* **The weather** does not land anywhere inside a room (`bShelterWeather`; the exposure is 0) and does right outside its
  walls: the rain seen through a window falls up to the wall.
* **The wind** is calm inside (`bShelterWind`: a shelter box, to the CPU sample in full and to the fluid as a slow pull,
  so the draught through the room lives). A door or window that is open and lets the air through (`bVentilate`; off: a
  closed glass window, light and sound only) is carved out of the fluid's walls (as wide as it is open) so the air flows
  through it, and to the CPU it is a short jet: the outdoor wind across it blows in or out. `SetOpenness` /
  `SetVentilate` at run time tell the wind (`UDreamWorldSubsystem::OnPortalChanged`), which looks at the walls there
  again (`MarkObstaclesDirty`). `DreamWorld.Portals <openness> [name]` opens and closes them from the console.
  Measured (`DreamWind.Gpu.FluidPortals`: a 6 m hut in a 9 m/s wind, its doorway upwind, a window across the room):
  with both open the air along the room's axis moves at 490 cm/s; a pane in the window, it shut, 110 cm/s.
