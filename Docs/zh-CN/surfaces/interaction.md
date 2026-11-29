---
title: 遮罩、屋檐与脚印
description: 遮罩笔刷、屋顶捕获、滴水线、脚印以及脚下的水。
---

<a id="masks-and-roofs"></a>

## 遮罩与屋顶

**遮罩笔刷**（`ADreamSurfaceMask`，或任意对象上的 `UDreamSurfaceMaskComponent`）会乘算天气在其下方留下的量——0 表示把该量遮掉，大于 1 则增强，按湿 / 水 / 雪 / 尘分别计算（结冰跟随湿，霜和雾凇跟随雪）：一块没有积雪的加热地面、一条保持干净的小路、一条排水沟里更多的水。从上方看的方框或圆形（天气区域的覆盖范围函数），在 *Fade Distance* 范围内衰减；重叠的笔刷相乘；`SampleSurface` 和各张贴图（覆盖图旁的遮罩贴图，`RT_DreamSurfaceMask`）都能看到它。**屋顶捕获盒**（`ADreamSurfaceRoofCapture`）从它内部所立之物——屋顶、雨棚、平台——的高度以上进行捕获，在它注册进游戏世界时、移动时以及 `CaptureNow` 时进行深度捕获，因此其下方保持干燥、无积雪，无需手动放置遮蔽盒。这些高度会写入遮挡图（相机附近最多四个盒），并在每次捕获时读回一次，因此该盒同时也是一处天气遮蔽：暴露度、雨的坠落路径和 `SampleSurface` 也能看到它。

<a id="eaves"></a>

## 屋檐

沿屋檐下缘放置的**滴水线**（`ADreamSurfaceDripLine`，或任意对象上的 `UDreamSurfaceDripLineComponent`；沿其 X 轴，长 *Length*）会在下雨时及雨停后滴水：滴水的强度（`DSF_EaveDrip`）跟随落在屋顶上的雨量，雨停后则跟随屋顶自身的液膜（屋檐处露天的状态，`SampleOpenSurface`）——只要液膜仍高于 *Drip From Wetness*（浸透液膜的 0.55）就持续滴水，随着变干滴数越来越少，因此阴凉、无风的屋檐滴水最久；结冰时则停止。*Drops Per Metre*（满雨时每秒 8 滴）决定滴数。水滴（`NS_DreamEaveDrips`：它们沿屋檐形成，自由落下，并溅落在每端下方描迹到的地面上）会使其落入的水洼泛起环纹（足迹图，靠近视野处）。`GetDripStrength`、`GetDropRate` 会查询它；`DreamSurface.Dump` 会列出每条滴水线及其强度、速率和活动粒子。展示关卡的小屋和门廊边缘都装有滴水线。`DreamSurface.EaveDrips` 会检查雨、变干过程以及水洼的环纹。

<a id="footprints"></a>

## 脚印

角色、脚或车轮上的**表面交互**组件（`UDreamSurfaceInteractionComponent`）会留下印记：每移动一个 *Step Distance*（或在 `PrintNow` 时）便向下描迹到地面，询问那里是什么（`UDreamSurfaceSubsystem::SampleContact`：干、湿、水洼、雪、尘、冰或霜，带有状态、水洼深度、积雪深度与剩余抓地力），并据此调用 `OnContact`——这里可放置脚步声或溅水声——然后用 `Stamp(Location, Radius, Strength)` 压下一个印记。印记会写入相机周围的**足迹图**（`RT_DreamSurfaceTrails`，在 *Trail Extent* 即 51.2 m 上为 1024²；由 `DDW_SurfaceTrails` 放置）：印记有多深、水被搅动得如何。材质会在被踩过处使雪和尘下陷（地形函数也会降低其积雪，卡通函数则切出硬边孔洞），并在脚步踏入处使水洼泛起环纹。随着新雪落下，印记会被填平（*Print Fill Hours* 小时的雪），风会将其吹平（*Print Wind Hours*），无论如何它们都会淡去（*Print Fade Hours*，游戏小时）；被搅动的水则在 *Ripple Seconds*（真实时间）内恢复平静。该图以自身尺寸的八分之一为单位跟随相机，并保留其携带过来的内容；离开该图的印记便消失了。足迹图只用于外观：`SampleSurface` 看不到这些印记。

<a id="water-underfoot"></a>

## 脚下的水

足迹图另外两个通道是水洼的水面，即一个小型波场（其高度和移动速度）在 GPU 上随每次更新推进一步（`TrailsCS`：九点波方程，各个方向都相同，因此环纹在网格上保持圆形）。踩入水洼会把水从脚下推开、压到地面；随后水会涌回，一道环纹在水洼上扩散并逐渐消失，水面恢复平整——*Wave Speed*（40 cm/s）、*Wave Seconds*（1.2：一个波存活多久）和 *Flow Back Seconds*（1.5），单位为真实秒，位于 *Project Settings ▸ Dream Surface ▸ Trails ▸ Water*。水在移动时，足迹图每帧更新。材质（`DSM_Wave`）会在水被推开处打开水洼，直至下方湿的地面，并沿波面倾斜其表面（`WaveStrength`；卡通函数会在陡峭的波上画出一条硬亮的线，`ToonWaveThreshold`，`ToonWaveBrightness`）。屋檐的水滴也会推动水面，因此滴水线会使其下方的水洼泛起环纹。与印记一样，它只用于外观。`DreamSurface.Gpu.PuddleWaves` 会检查孔洞、环纹以及之后恢复平整的水面。

<a id="a-walker"></a>

## 行走器

`ADreamSurfaceWalker` 会绕 *Center*（*Radii*）以 *Speed*（1.2 m/s）沿椭圆行走，贴地（描迹）并朝向行进方向，其两只脚（表面交互组件）每隔半个 *Stride* 交替迈步：在雪和尘中留下印记，推开水洼并搅起环纹，无需角色或动画。它的身体是立在其轴心上的任意网格；任何其他随身体移动的东西都可以附着到它上面。`DreamSurface.Walker.Frame [behind] [height] [pitch] [side]` 会把视角放到它身后（镜头巡览的跟随视角）。`DreamSurface.Walker` 会检查它的步速、循环和交替的印记。

控制台：`DreamSurface.Dump`、`DreamSurface.Remap`（重新积分）、`DreamSurface.SaveMaps [name]`（PNG 输出到 `Saved/DreamSurface` 下）、`DreamSurface.IntegrateEveryFrame 1`（用于测量一次积分）、`DreamSurface.Stamp <x> <y> [radius] [strength]`（一个印记）和 `DreamSurface.Walk <x0> <y0> <x1> <y1> [stride]`（一串脚印）。
