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

在左右脚的骨骼插槽上各挂一个 **Dream Surface Interaction** 组件（`UDreamSurfaceInteractionComponent`），打开 *Shoe Print*，让组件局部 X 轴指向脚尖。每移动一个 *Step Distance* 就会向下检测地面。只想跟随动画落脚时，关闭组件的 **Start with Tick Enabled**，在每次落脚通知里对相应的脚调用 `PrintNow`。积雪较厚时要让向下的检测距离能到达碰撞地面。组件复用 `SampleContact` 的地表状态、水洼深度、雪深和抓地力，`OnContact` 可以触发声音。同一步也能压弯[植物](plants.md)。关闭 *Shoe Print* 可保留圆形印记。`Stamp` 仍画圆形。C++ 的 `ReportStep` 用水平速度决定鞋尖方向，车轮与静止接触使用圆形。

### 走远后再回来

相机附近的 `RT_DreamSurfaceTrails` 默认为 1024²，覆盖 51.2 米，每次移动范围的八分之一。红通道记录压力，其余通道记录水面扰动和波动。雪印按位置另存在当前世界的内存中。暂停时间时，平移镜头只需补回新进入画面的区域。时间推进时，系统按每处脚印实际受到的降雪和风分批刷新。即使镜头在屋檐下，露天的脚印也会继续变浅。距离本身不会淘汰雪印，回访也不会重放水花、声音或植被受力。尘土印记和水波只保留在局部范围。

在 **Dream Surface → Trails** 或「脚印和涟漪」卡片的高级选项中，**可保留的雪印数** 默认为 131,072。满额后先移除最早的记录，设为 0 可关掉远处记录。默认会按游戏时间自然消退，受 *Print Fill Hours*、*Print Wind Hours* 和 *Print Fade Hours* 控制。开启 **保留雪印至融雪** 后，风、新雪和自然沉降都不会使压痕变浅。雪融尽或水淹仍会清除压痕。地表滚动窗口移出较早的天气和水位记录时，系统会分批计算它们对各处雪印的影响。直接跳过的日期不会沿用上次强制设置的天气。切换世界或回拨时间会清空历史，当前没有跨存档或网络同步。

水波和印迹共用的即时队列每次最多接收 256 次接触。队列满时，已开启历史记录的雪印仍会通过雪层更新显示，超出的接触不再搅动水面。地表记忆窗口内若已无支撑脚印的雪，后续新雪不会恢复原来的压痕。

估算容量时要把所有角色、去程和回程一起算进去。一个人每 50 厘米一步，往返各走 100 公里，算上起点共需 400,001 条。将上限设为 524,288 条可留出一些余量，记录随脚印增长而分配，最多可设 1,048,576 条。希望一路下雪回来还能看到原来的深浅时，同时开启**保留雪印至融雪**。

用 `DreamSurface.Prints` 或 `GetSnowPrintCount` 查看记录数。回访时会补算尚未处理的天气影响。用 `DreamSurface.Prints clear` 或 `ClearSurfacePrints` 清空压痕与历史，水波会继续自然平息。[地形材质](materials.md#snow-prints)负责下陷。碰撞、`SampleSurface` 和 `SampleContact` 的雪深仍按未压实的地面计算。

<a id="water-underfoot"></a>

## 脚下的水

足迹图另外两个通道是水洼的水面，即一个小型波场（其高度和移动速度）在 GPU 上随每次更新推进一步（`TrailsCS`：九点波方程，各个方向都相同，因此环纹在网格上保持圆形）。踩入水洼会把水从脚下推开、压到地面；随后水会涌回，一道环纹在水洼上扩散并逐渐消失，水面恢复平整——*Wave Speed*（40 cm/s）、*Wave Seconds*（1.2：一个波存活多久）和 *Flow Back Seconds*（1.5），单位为真实秒，位于 *Project Settings ▸ Dream Surface ▸ Trails ▸ Water*。水在移动时，足迹图每帧更新。材质（`DSM_Wave`）会在水被推开处打开水洼，直至下方湿的地面，并沿波面倾斜其表面（`WaveStrength`；卡通函数会在陡峭的波上画出一条硬亮的线，`ToonWaveThreshold`，`ToonWaveBrightness`）。屋檐的水滴也会推动水面，因此滴水线会使其下方的水洼泛起环纹。与印记一样，它只用于外观。`DreamSurface.Gpu.PuddleWaves` 会检查孔洞、环纹以及之后恢复平整的水面。

<a id="a-walker"></a>

## 行走器

`ADreamSurfaceWalker` 会绕 *Center*（*Radii*）以 *Speed*（1.2 m/s）沿椭圆行走，贴地（描迹）并朝向行进方向，其两只脚（表面交互组件）每隔半个 *Stride* 交替迈步：在雪和尘中留下印记，推开水洼并搅起环纹，无需角色或动画。它的身体是立在其轴心上的任意网格；任何其他随身体移动的东西都可以附着到它上面。`DreamSurface.Walker.Frame [behind] [height] [pitch] [side]` 会把视角放到它身后（镜头巡览的跟随视角）。`DreamSurface.Walker` 会检查它的步速、循环和交替的印记。

控制台：`DreamSurface.Dump`、`DreamSurface.Remap`（重新积分）、`DreamSurface.SaveMaps [name]`（PNG 输出到 `Saved/DreamSurface` 下）、`DreamSurface.IntegrateEveryFrame 1`（用于测量一次积分）、`DreamSurface.Stamp <x> <y> [radius] [strength]`（一个印记）和 `DreamSurface.Walk <x0> <y0> <x1> <y1> [stride]`（一串脚印）。
