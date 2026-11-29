---
title: 水体
description: 水位和浑浊度随降雨变化的水体，以及焦散和洪水。
---

天气所填充的水体（模块 `DreamWater`）：池塘、湖泊、河流，其水位随降雨上升、雨后回落，变浑浊后再澄清。它不绘制水：在任何水——池塘的网格、湖泊、引擎 Water 插件的水体——的通常水面处放置一个 **Dream Water Body**（`UDreamWaterBodyComponent`）：

- 组件的高度是**通常水位**；*Extent* 是水体围绕它的范围（沿其 yaw），*Depth* 是底部向下延伸多深；
- **水位**是一个水桶（*Rules*）：天气在其上的降雨（此处为 `SampleWeather`，满雨时 *Rain At Full* 毫米每小时）落在水面上，以及落在其周围水面的 *Catchment Ratio* 倍面积上，并汇入其中；上涨的部分会经其出口排回，每 *Drain Hours* 排掉一半；下降的部分会由地下水回填，每 *Refill Hours* 回填一半（很慢：一段干旱会把它抽低）；温暖晴朗的日子会蒸发 *Evaporation Per Day*（在 20 C 及以上，-5 C 以下不蒸发，满云时蒸发三分之一）；它保持在通常水位以上 *Max Rise* 和以下 *Max Drop* 的范围内。使用默认值时，一小时的满雨会使池塘上涨约 16 cm，而一整天的满雨会把它灌到池沿；
- **浑浊度**，0 为清澈，……1 为所能达到的最浑浊程度：降雨每使它上涨 1 cm，就按 *Turbidity Per Cm* 使其变浑浊，泥沙每 *Clear Hours* 沉降一半；
- **分段**：低（低于 *Low Below*）、正常、高（高于 *High Above*）、溢出（达到 *Max Rise*），每个边界都有几 cm 的余量；`OnBandChanged`（蓝图）和 `OnBandChangedNative`（C++）会在它移动到另一段时发出通知；
- 它提供的内容：`GetLevelOffset`（相对通常水位的 cm 值）、`GetSurfaceHeight`、`GetBaseHeight`、`GetBottomHeight`、`GetTurbidity`、`GetBand`、`GetState` / `SetState`（手动设置水位；*Hold* 会将其保持在该处）、`Covers`、`GetDepthBelowSurface`。*Move Owner* 会随水位抬升它所在的 Actor（池塘的网格会随之升降）。

水子系统（`UDreamWaterSubsystem`）每一帧按每个水体上方天气中的世界时间移动它（以一刻钟为步长），在时钟向前跳跃时对它们进行结算（按跳跃的小时数，最多两天，使用当前天气），随世界快照保存和恢复它们（`FDreamWorldSnapshot`，按 Actor 和组件），并在共享集合 `DDW_Water` 中指出视图位于哪个水体的上方或内部——在视图所处区域的水体中，取水面最近的那个（`FindWaterAt`、`GetViewWater`）——：

| | |
|---|---|
| x | 视图所在水体的水面高度（世界 cm；无水体时为 -1e6） |
| y | 其浑浊度，0..1 |
| z | 视图在其水面下的深度（cm；在水面以上时为 0） |
| w | 其水位相对于通常水位的变化（cm） |

z（以及 y）是水下视觉效果淡入所依据的量：该效果——水下的雾、其浑浊颜色、晃动、水面与视图相交的那条线——留给后续的水体模块；水体、其深度以及视图在水体中的位置都在这里为它备好。`DreamWater.Bodies [offset cm [turbidity] | hold | release]` 列出各水体（它们的水位、分段、浑浊度、其上方的降雨），并设置或保持它们。`DreamWater.Model` 检查水桶（一小时的降雨、池沿、排水、泥沙沉降、一段干旱、各分段）；`DreamWater.Body` 检查稳定降雨中的一个池塘（水位高、浑浊、已收到通知、网格已抬升、已被找到、视图位于其下、快照）。

<a id="caustics"></a>

## 焦散

开启 *Caustics* 后，水体会通过一个贴花将太阳的焦散投射到其水下的一切——底部、池壁、立在水中的物体——贴花从水面略上方一直延伸到其底部以下（`M_DreamWaterCaustics`）：一张移动的光网（两层游走的单元，横向尺寸为 *Caustic Size*，由缓慢的涌浪弯曲，速度为 *Caustic Speed*），沿光线方向按深度偏移（它位于产生它的光线所落之处），叠加到所落到的物体上而不改变其材质（只写入贴花的自发光；引擎会以贴花的不透明度乘以它的自发光来叠加，因此仅用于添加光线的贴花会写入不透明度 1，而不是 0）。亮度：主光源的颜色与照度（`DDW_MainLight`，因此它会跟随太阳、阴天和夜晚）乘以 *Caustic Strength*，随深度按 *Caustic Fade Depth* 衰减、随浑浊度衰减、靠近水面时衰减（水面上没有），并随太阳降低而衰减。它会透过清澈的水面显现（演示中的 `M_DreamWaterClearDemo`，半透明），也会在剖切水体的水下显现；贴花完全不知道阴影，因此光网也会落在水池自身池壁投下的阴影中。仅当水位移动了半 cm 时，贴花才会移动。

展示关卡里有两个：池塘（其网格随水位升降，并向外延伸到岸下，因此上涨的水会漫过凹地的两侧并汇入下一个凹地；其池沿高 30 cm）和一个在阳光下的高架清水水池，焦散投射在其池底、池壁和一块石头上。强制导览会在正午拍摄水池，然后拍摄干燥的池塘、降雨六小时后（达到池沿、浑浊）的池塘以及干燥一天后的池塘（`Caustics`、`PondDry`、`PondRain`、`PondAfter`）。

<a id="floods-on-the-surfaces"></a>

## 地表洪水

当水体的水高出地面时，表面就处于水下（DreamSurface，`DreamSurfaceShared.h` 中的 `DSF_FloodWater` / `DSF_StepFlood`，CPU 与表面贴图同样如此）：水膜与凹坑被充满，积雪、尘土与冰雹随水消失。表面记忆的每一步都会记录水体当时的状态（它们的面积、偏航、水面与浑浊度；本次会话从未见过的步骤则按它们现在的样子处理），因此洪水像任何天气一样被累积：水退去后地面仍然潮湿，凹陷处积满，并像湿地面那样逐渐变干——湿地痕迹比洪水本身还要多留存数小时。泥泞的洪水会留下淤泥（状态的 `Silt`，S3.z；`Flooded` 是 S3.y）：水还在时它不断累积（最泥泞的情况下六小时即满），水退去后它沉入地面（每两天减半），并在雨中被冲刷掉（一场完整的雨四小时内将其冲净）。表面材质在天气的各层之下显示它——颜色朝 *Silt Color* 靠拢，幅度由 *Silt Amount* 决定（淤泥达到一半即完全生效），粗糙度朝 *Silt Roughness* 靠拢，作用于朝上的面，成片地变薄——因此地面潮湿时它是深色的湿泥，之后则是一层浅色的干泥硬壳。查询会在自己的点上询问（在表面之下、位于某水体的区域内，即处于其水下）；贴图则从风的运行时地形风图获取地面高度（在它不知道表面的地方不会发生洪水：让水体自身的网格不参与碰撞，否则它的顶部会遮挡地面）。`DreamSurface.At x y z` 打印某一点的状态，`DreamSurface.SaveMaps` 叠加洪水（淹没为红色，淤泥为绿色）。强制巡览会在水退去几小时后拍摄池塘的淹没环带（`PondReceded`）。`DreamSurface.Flood` 检查它在水下、离开水面、变干以及淤泥残留的情况。

<a id="driving-the-engines-water-plugin"></a>

## 驱动引擎的 Water 插件

DreamWater 不依赖 Water 插件；在你的项目中根据偏移量驱动它的水体（用蓝图或 Dream Water Body 旁边的一个小组件）：

- **湖泊或海洋**（`AWaterBodyLake`、`AWaterBodyOcean`）：将水体 Actor 从摆放高度向上移动 `GetLevelOffset()`（或在水体 Actor 自身上设置 Dream Water Body 的 *Move Owner*）；它所拍打的岸线会跟随该 Actor；
- **河流**（`AWaterBodyRiver`）：按偏移量抬高其样条点（`USplineComponent::SetLocationAtSplinePoint`，保持每个点的摆放高度），如果希望两端岸线固定，则抬高中段最多；
- 修改水体后，必须通知渲染它的 Water Zone（`UWaterBodyComponent::UpdateAll` 或 `AWaterZone::MarkForRebuild`）：这会重绘该区域的纹理，因此要在水位移动了几 cm 时再做，而不是每帧都做（水位是在数分钟的游戏时间内移动的；`OnBandChanged` 或几 cm 的变化是个好时机）；
- 浑浊度由水材质来呈现：将 `GetTurbidity()`（或在视图所在位置用 `DDW_Water.y`）输入到它的吸收或散射颜色中。
