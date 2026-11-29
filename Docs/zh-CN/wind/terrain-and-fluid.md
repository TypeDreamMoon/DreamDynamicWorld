---
title: 地形风图与风流体
description: 来自运行时地形风图与烘焙地形风图的风影，以及围绕墙体的风流体。
---

<a id="the-runtime-terrain-map"></a>

## 运行时地形风图

无需烘焙任何内容，风在运行时会观察相机周围的关卡，算出与烘焙地形风图相同的三件事——墙体在何处投下风影，地面如何在脊线上加速风、在洼地中减速风，以及坡面把风引向哪个方向——对���式加载、移动和程序化生成的世界同样适用。*Project Settings ▸ Dream Wind ▸ Terrain | Runtime* 默认开启（`bRuntimeTerrain`）：

* 两级跟随相机：**近** 256 m、1 m 纹素（`RuntimeNearExtent`、`RuntimeNearResolution`），用于墙体和房屋的风影；**远** 2 km、8 m（`RuntimeFarExtent`、`RuntimeFarResolution`），用于山丘：山丘的加速与引导，以及延伸到 `RuntimeFarShadowRange`（500 m）的风影。每一级都是覆盖世界的环形缓冲，因此相机移动时只查看进入视野的那一条带（每次查看关卡的八分之一）。
* 高度来自相机上方 `RuntimeCaptureAltitude`（1 km）处的俯视深度捕获，不含植被、草、粒子、半透明、骨骼网格、贴花和穿透 Actor。每帧最多运行一次捕获：优先处理刚进入视野的部分，否则每 `RuntimeRefreshInterval` 帧（4），处理每一级 `RuntimeRefreshStrips`（16）条刷新带中的下一条，各级轮流，因此被移动的建筑或流式载入的单元格会在约两秒内自行显现。移动大型阻挡物的玩法逻辑可调用风子系统上的 **`MarkObstaclesDirty(Bounds)`**，让该包围盒立即重新查看。
* 高度发生变化或风向转过 5° 时，计算通道会把高度转换为派生图：从模糊后的高度得出加速与引导（烘焙的 `RuntimeShape` 设置），以及沿当前风向扫掠出的风影高度（近处 `OcclusionRange`、远处 `RuntimeFarShadowRange`，每 cm 下降 `OcclusionSlope`）。位于风影高度以下的采样按 `OcclusionStrength` 损失风力，并在其下方 `RuntimeShadowFadeBand`（1 m）内渐入。每级一次纹理读取取代了烘焙地形风图的 12 次采样步进。
* **CPU 侧。** 玩法、布料、天气的屋顶检测和 CPU 风采样读取自己的一套网格：相机周围 64×64 个 4 m 的单元格，其高度来自通过关卡碰撞的异步盒体扫描（每帧 256 个，之后每帧再扫一行），并以同样的方式派生。它不需要渲染器，因此专用服务器也有。尚未扫描的单元格把采样交给烘焙地形风图。
* 读取它的有：材质（`MF_DreamWindSample`）、Niagara（风 DI）、动态体积、天气的暴露度以及地表遮挡图。同一时间只有一个世界拥有共享渲染目标（`DreamWorldSharedTargets`）：在 PIE 中打开多个世界时，其他世界回退到烘焙地形风图；每个世界都有自己的 CPU 网格。
* **烘焙地形风图保留**作为回退：用于运行时地形风图关闭的地方（`bRuntimeTerrain`、`DreamWind.RuntimeTerrain 0`、没有 SM5 计算、移动端），以及水洼的地面凹陷。两者都开启时，运行时地形风图在它已查看过的范围内优先。
* 在风场测试关卡上测得（RTX 4070 Ti SUPER，1920×1080，40 000 根草叶，`Measure-ShowcaseGpu.ps1 -Scene WindField`）：使用运行时地形风图时，风影占用帧时间的 **0.04–0.30 ms**，而烘焙步进为 0.71–0.74 ms；其捕获散布与派生通道在运行的帧中占用 0.06 ms。每次场景捕获都是一次渲染，固定开销约 0.3 ms，因此它们被分散开。

<a id="walls-block-the-wind"></a>

## 墙体阻挡风

使用烘焙地形风图时，每个采样还会逆风穿过烘焙高度做步进（在 `OcclusionRange` 上取 12 个采样点，近采样处更密，每个点读取其纹素至少与步长等宽的最大高度层级，在采样点处和步中点处各读一次——因此一纹素宽的墙不会被跨过，风影也保持平滑）。任何高出采样点的物体都会为其投下阴影：紧邻其后方完全遮蔽，到逆风 `rise / OcclusionSlope` 处衰减为零（0.2 = 五个高度）。在实心体内部风是静止的。`OcclusionStrength`（0.9：背风处仍有少量空气流动）、`OcclusionRange`（30 m）和 `OcclusionSlope` 是项目设置；风影跟随*当前*风向，因此转动风向会移动每一道风影——CPU 采样、材质、Niagara 和体积都按相同方式步进。它是 2.5D 的：悬挑、桥梁和带屋顶的房间需要为下方空间提供一个 `Shelter` 盒体。不应投下阴影的物体——参见[搭建关卡](index.md#setting-up-a-level) 中的穿透组件。

<a id="the-wind-fluid"></a>

## 风流体

动态体积被作为相机周围的风流体求解（*Project Settings ▸ Dream Wind ▸ Volume | Fluid*，`bFluid`，默认开启）：空气绕过建筑流动，在其侧面加速，涡流从墙角甩出并填满 L 形建筑的凹口，在建筑后方又折回墙体。它是视觉风——材质和 Niagara 像以前一样读取它（`MF_DreamWindSample`，风 DI）；CPU 采样不读取它（玩法保持确定性，专用服务器没有它）。

* 两套网格，即体积所用的网格（`VolumeResolution` 64×64×32，在 epic 画质级别下；其他级别会缩放它们，参见[画质级别](../quality.md)）：**近** 1 m 单元格（64 m 宽、32 m 高），**远** 4 m（256 m、128 m），每 `FluidFarStepInterval`（2）帧步进一次，每步长度相同，期间保持其窗口。它们位于相机下方的地面上（向下嵌入 `FluidCellsBelowGround` 个单元格；相机远高于地面时它们随之升高），并以整单元格为单位跟随；跳变超过网格的四分之一时重新开始。
* 每帧、每套网格：让空气沿自身输运（半拉格朗日；近网格上用 MacCormack，`bFluidMacCormack`，足够锐利以让墙角的剪切卷起）、近网格上的涡量约束（`FluidVorticity`，0.4）、源项、向背景的拉回，然后是压力：以上一帧的压力为初值做红黑 Gauss-Seidel（近处 `FluidPressureIterations` 8 次、远处 `FluidFarPressureIterations` 4 次，超松弛系数 `FluidPressureRelaxation` 1.5）、沿墙体的自由滑移、速度上限（`FluidMaxSpeed`）和 NaN 防护。
* 网格所保存的是流体相对于背景风（解析风 + 地形贴图）的偏差。背景风在每个单元格、每个点上都会重新求值，因此它的阵风原样通过、不会被模糊；流体在内部于 `FluidNudgeTime`（10 s）内被拉向它，且不包含地形贴图的风影（风影由墙产生），而在沿侧面和顶部的 `FluidSpongeCells`（4）范围内收紧至 `FluidSpongeTime`，使开放的边界不产生反射。在这层海绵区中，近处网格采用远处网格的风（其外部的情况由此进入）；在内部，它求解自己的墙。体量的偏差是相对于消费者所求值的带风影背景来度量的，因此消费者像以前一样加上它。
* **墙。** 来自引擎的全局距离场（`bFluidDistanceField`）：三维的，因此空气能从桥下和拱门中穿过。风会请求渲染器在流体运行期间保持该距离场为最新（项目需要启用 *Generate Mesh Distance Fields*；参见[全局距离场](debugging.md#global-distance-field)），其视图在场景之后查询墙（新单元格立即查询，其余每帧八分之一，因此移动的建筑会在八帧内显现）。当有表面位于距其中心 `FluidWallThickness`（0.45）个单元格以内时，该单元格即为墙——比单元格更薄的墙仍保持水密，位于单元格边界上的面保持原位；远处网格使用相同的厚度（cm）。在距离场没有内容的地方（其裁剪贴图之外、`DreamWind.Fluid.DistanceField 0`、无距离场），墙来自地形贴图的高度（2.5D：运行时贴图中该单元格下方的纹素，或烘焙贴图中覆盖该单元格的最大高度）。网格体不影响距离场光照的 Actor 在三维中不是墙（草地场的网格体已关闭）。薄片没有可供距离场使用的内部，因此由平面网格体做成的地面对流体不可见（空气会从它下面流到网格底部）：请给地面以厚度（地形、板块）。
* 墙单元格会把其旁边空气的运动交给消费者（地面上的草、墙上的叶子就位于其中）。
* **什么在搅动它。** 源（`UDreamWindSourceComponent`，即冲量）像以前一样把空气混合向其速度，径向源除外：在流体中，径向源是一种**膨胀**——空气在其球体内出现，被压力推出去，因此爆炸会绕过墙并在墙后卷回（CPU 采样保留径向爆发）。`AddExplosion(Position, Radius, Strength, Duration)` 就是这样一个源：以 `Strength` cm/s 从球面流出。**运动物体**——在任何会移动的物体上使用 `UDreamWindMoverComponent`（仅视觉：CPU 采样看不到它们；只有距相机最近的 `MaxMovers` 个，32，才计入）：一个 *Capsule*（角色、载具；沿组件的 Z 轴站立，以其为中心），其空气随之移动（`bObstacle`：站在风中时它有背风侧），并在其后方拖出一条宽 `WakeLength` 的尾流，速度为自身速度的 `Push`（角色为 0.5，载具为 1）；一个 *Rotor*，其下洗气流（沿 −Z 方向 `RotorThrust` cm/s，向下 `RotorReach`）在地面上扩散成环。速度即该组件自上一帧以来的移动量。每条记录只到达其覆盖范围下方的 8×8×8 单元格瓦片；小于一个单元格的记录会铺到一个单元格上并按比例减弱。
* **谁读取它。** 材质与 Niagara 和以前一样（风的 DI 的 `SampleWind` 会加上体量；飘落的树叶和碎屑跟随涡流）。降水：每条降落路径在落地处会被 CPU 的风倾斜（墙后更直），每个雨滴、雪花、尘埃、冰雹粒和雨夹雪都会在其上叠加流体的偏差（`DreamWindDeviation` 模块，即 DI 的 `SampleWindDeviation`）乘以其所属层的 `WindResponse`（雨和冻雨为 1，雨夹雪为 0.5，冰雹为 0.05），作用范围在其路径几米之内（`MaxOffset`）；若某个粒子被风吹到其下方顶面之下（进入屋顶下），它就在那里消亡，因此雪只留在室外。声音（听者）和风的相机抖动读取 `SampleWindVisual`：CPU 采样加上该点处的流体，从 GPU 回读时延迟两三帧（每帧最多 16 个点，`bFluidProbes`）；`UDreamWindForceComponent::bUseVisualWind`（默认关闭）会用它推动装饰性刚体。Gameplay 仍使用 CPU 采样。
* 在 `bFluid` 关闭时，仍保留残余体量（源的尾流被携带并衰减，无墙）。
* 在风场测试关卡上测量（RTX 4070 Ti SUPER，1920×1080，`Measure-ShowcaseGpu.ps1 -Scene WindField`）：近处网格 **0.13 ms**，远处网格在其步进的帧上为 0.08 ms（每隔一帧步进一次：平均每帧 0.04 ms），墙的查询为 0.01 ms；距离场自身的更新约 0.09 ms（只有本来就不会保留它的项目才需付出：使用软件 Lumen 或距离场 AO 时不需要）。以流体替代残余体量：帧时间 +0.2 ms。压力处理后剩余的散度：平均为速度的 0.2 %。
