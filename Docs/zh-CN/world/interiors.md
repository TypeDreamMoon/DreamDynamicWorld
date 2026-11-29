---
title: 室内、房间与门户
description: 视角探测，以及用门和窗为光、声音、天气和风划定的房间。
---

<a id="indoors"></a>

## 室内

时钟会探测视角（`GetViewOcclusion`）：围绕相机的一圈圈射线，每帧几条，每 0.35 s 完成一整圈，据此判断视野有多封闭（*Interior*）、头顶是否有屋顶（*Overhead*）以及哪些侧面是关闭的。在室内，天空会提升曝光（`InteriorExposureLift`，2.5 EV：只透过门窗采光、几乎没有反弹光的房间，在 1 时仍然是暗的）并提高天光（`InteriorSkyLightScale`，2.5）：使用 Lumen 时天光会被遮挡，因此门窗透进来的部分变亮，而角落保持昏暗。没有 Lumen 时不会有任何反弹光进入；此时 `bInteriorFill`（默认关闭）会添加一层忽略遮挡的微弱补光（室外天光的 `InteriorFill`，共享环境渐变也相同）。两者都无法单独照亮窗户很小的房间：还是要像关卡本来就会做的那样在其中放置灯光。高度雾在室内会推迟 `InteriorFogStart`（15 m）才开始，因此雨或雾堤加浓的雾不会充满房间（在此之前它被曝光提升，呈现为灰色薄雾），而门窗外的陆地则保留其雾。太阳和月亮在室内也可以缩放；`DDW_Interior` 会把视角处于室内的程度传递给材质。设置项（通道、范围、一圈的长度、平滑）位于 *Project Settings ▸ Dream Dynamic World ▸ View Probe*。

<a id="rooms-doors-and-windows"></a>

## 房间、门与窗

射线只是猜测；关卡可以给出确切答案。一个 **Dream Interior**（`UDreamInteriorComponent`，或 `ADreamInterior` actor：围住房间的一个盒体，边界到其墙体内侧）及其 **Dream Portals**（`UDreamPortalComponent` / `ADreamPortal`：一扇门或窗，在组件的 YZ 平面内为 `Width` x `Height`，+X 指向房间外，`Depth` 穿过墙壁；它属于其盒体所包含或紧靠的那个房间）：

* **视角**：房间内的视角被视为处于室内、头顶有屋顶，除门窗打开之处外每个侧面都是关闭的——每个开口按其占据视角的多少计算（`Openness` 乘以其表观大小），天窗（+X 朝上）则打开屋顶——`FDreamViewOcclusion::Opening` 指向这些开口。它在房间各面内侧 `FadeDistance`（80 cm）的范围内取代射线，因此门口会形成渐变；在每个房间之外，仍由射线决定。
* **声音**：室外的声音（雨、风、雷）从开口传来：声像朝向 `Opening`，开口越大，声音越响、越不沉闷。
* **天气**不会落在房间内的任何地方（`bShelterWeather`；暴露量为 0），而在墙外则照常落下：透过窗户看到的雨会一直下到墙边。
* **风**在室内是静止的（`bShelterWind`：一个遮蔽盒，对 CPU 完全采样，对流体则是一种缓慢的牵引，使穿过房间的气流得以存在）。一扇打开并让空气通过的门或窗（`bVentilate`；关闭时：一扇关闭的玻璃窗，只透光和声）会从流体的墙体中挖出（宽度等于其开启程度），让空气从中流过，而对 CPU 来说它是一股短射流：吹过它的室外风会向内或向外吹。运行时的 `SetOpenness` / `SetVentilate` 会告诉风（`UDreamWorldSubsystem::OnPortalChanged`），风会重新查看那里的墙体（`MarkObstaclesDirty`）。`DreamWorld.Portals <openness> [name]` 可从控制台打开和关闭它们。实测（`DreamWind.Gpu.FluidPortals`：一座 6 m 的小屋处于 9 m/s 的风中，门口迎风，房间对面有一扇窗）：两者都打开时，沿房间轴线流动的空气速度为 490 cm/s；窗上装一块玻璃、将其关闭时为 110 cm/s。
