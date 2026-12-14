---
title: 表面材质与玻璃
description: 用于道具、地形、卡通表面以及窗户和车辆玻璃的材质函数。
---

<a id="materials"></a>

## 材质

在材质的属性末端接入一个节点（输入和输出 Material Attributes）：

| 函数 | 用于 | 天气的作用 |
| :-- | :-- | :-- |
| `MF_DreamSurfaceWeather` | 道具、建筑 | 湿：多孔表面变暗，硬质表面变得更光亮，粗糙度最低降到 0.2–0.35（模糊的高光与反射，绝不会是镜面）；金属不会变暗；积水出现在朝上表面的低洼处（暗、镜面般光滑、平整）；积雪先在朝上的表面堆积，陡坡最后，并在数米范围内柔和地变薄；积雪下有积尘；积雪下有寒冷：冰釉像水一样使表面变暗，并带上冷色调变得光亮，冻结的水洼呈乳白色、平整且带裂纹，霜以哑光、闪烁的晶体使表面发白却不遮盖它（最多在朝上的表面），雾凇在朝上的表面以及圆润的边缘和拐角处（即网格的平滑法线偏离其平整面的地方）长成细密的白色羽状，宽阔的竖直表面上很少；霜在变薄时碎成细小的团块；积雪下有冰雹：朝上的表面散落着直径约一到两厘米的冰白色颗粒，每颗都是捕捉光线的小圆顶，积水上很少；堆积起来则是一片白色覆盖（远处颗粒融入它们所覆盖的那部分，没有闪烁） |
| `MF_DreamSurfaceWeatherTerrain` | 地面 | 与之相同，并且积雪会从地面隆起：默认使用 World Position Offset，或配合 *Nanite Tessellation* 开关使用 Displacement（将位移幅度设为 *Max Snow Depth*） |
| `MF_DreamSurfaceWeatherToon` | 卡通表面 | 色带发生偏移而不是变暗：色块的值略微下降、饱和度上升，粗糙度下降（卡通材质会将其解读为更宽的高光带）；粗糙度永远不会低于 0.4，因此受光的卡通材质能保持引擎反射的模糊效果；硬边水洼，带廉价的天空反射和明亮边缘；硬边积雪，边缘不规则，还有灰尘；雨凇会把色块推向淡冰色调并加宽高光带，冻结的水洼是带裂纹线的硬边淡色色块，霜和雾凇则是带稀疏闪光点的硬边白蓝色覆盖层；冰雹是硬边白色颗粒，每颗带一道阴影月牙，堆积成硬边白色覆盖层 |
| `MF_DreamGlassRain` | 窗玻璃、车窗玻璃 | 下雨时水珠会汇聚在玻璃上，时聚时散；偶尔一颗会沿着蜿蜒的路径流下，留下一条细细的水痕和几颗小水珠，并擦掉沿途经过的水珠；雨停后，停留的水珠在玻璃仍湿润时保持不动，随着玻璃变干而消失；平面的玻璃（天窗）只会得到停留的水珠，以及积雪；在车辆的玻璃上，气流会推动水珠移动，雨刷会把它们扫走（见下文） |
| `MF_DreamSurfaceSample` | 你自己的 | 世界位置处的湿润、水、雪、灰尘和暴露程度，以及冰、霜、雾凇和冻结水，还有冰雹 |
| `MF_DreamWaterRipples` | 你自己的水体 | 切线空间法线上的雨滴涟漪（池塘、喷泉），数量与视野中的降雨一致 |

<a id="snow-prints"></a>

## 雪地压痕

把地表材质属性送进 `MF_DreamSurfaceWeatherTerrain`，将包含 World Position Offset 和 Pixel Depth Offset 的完整结果接回材质。演示地面使用默认的粗网格方案。积雪整体抬高，脚印处沿视线计算凹陷。*Print Depth* 默认为 6 厘米，薄雪至少保留局部厚度的 18%。*Print Occlusion* 控制坑壁明暗。*Print Pixel Depth Scale* 控制额外写入深度缓冲的量，上限为 1 毫米，以减少粗网格自阴影。*Snow Grain* 控制结团、雪晶和松散的边缘，设为 0 可恢复平滑表面。

网格间距明显小于鞋底宽度时，开启 *Dense Snow Prints* 可直接压低顶点。使用已启用镶嵌的 Nanite 网格时，开启 *Nanite Tessellation*，位移幅度设为 *Max Snow Depth*，中心设为 0。这两种方式都跳过额外像素深度。碰撞保持不变。踩踏组件与远行保留见[脚印](interaction.md#footprints)。

<a id="tuning-the-look"></a>

## 调整外观

天气对表面产生的影响是在编辑器中按材质实例设置的：天气函数所应用的每一处偏移、边缘和颜色都是一个材质参数，其默认值即上文所述的外观。将一组材质共用的值放在父实例中，让这些材质继承它们。

| 组 | 参数（默认值） |
| :-- | :-- |
| *Weather Look*（写实，地形） | 湿润：`WetValueHard` 0.85 和 `WetValuePorous` 0.4（湿润的硬质/多孔表面保留多少颜色），`WetRoughHard` 0.2 和 `WetRoughPorous` 0.35（其降低到的粗糙度）；水：`PuddleValue` 0.35，`PuddleRoughness` 0.02，`RippleStrength` 0.35，`WaveStrength` 0.6；雪：`SnowColor`，`SnowRoughness` 0.6，`SnowCoverGain` 1（高于 1 时少量降雪会更快覆盖），`PrintDarken` 0.12；灰尘：`DustColor`，`DustAmount` 0.85，`DustRoughness` 0.95；寒冷：`IceTint`，`IceRoughness` 0.06，`IceValue` 0.8（覆冰表面保留多少颜色），`FrozenPuddleColor`，`FrozenPuddleRoughness` 0.15，`FrostColor`，`FrostRoughness` 0.75，`FrostCoverGain` 1，`FrostGlints` 0.5（霜的闪耀程度），`RimeBrightness` 1.04，`FrostAmount` 0.5 和 `RimeAmount` 0.9（满霜/雾凇使表面变白的程度：霜会让表面透出来）；冰雹：`HailColor`，`HailRoughness` 0.35，`HailCoverGain` 1（高于 1 时少量冰雹会更快变白），`HailBumps` 0.6（冰雹颗粒使法线倾斜的程度） |
| *Toon Weather Look* | 湿润：`ToonWetValueDrop` 0.18，`ToonWetSaturationBoost` 0.35，`ToonWetRoughnessScale` 0.35（高光带的拓宽程度）；边缘：`ToonEdgeWidth` 0.05（每个硬边缘宽度的一半：0 为切线），`ToonRoughnessFloor` 0.4；水：`ToonPuddleThreshold` 0.5（更低、更宽的水洼），`ToonPuddleValue` 0.45，`ToonPuddleSkyReflection` 0.55，`ToonPuddleRoughness` 0.05，`ToonPuddleRimWidth` 0.2，`ToonPuddleRimColor`，`ToonRippleBrightness` 0.18，`ToonWaveThreshold` 0.15，`ToonWaveBrightness` 0.2；雪：`ToonSnowThreshold` 0.5，`ToonSnowColor`，`ToonSnowRoughness` 0.7，`ToonPrintThreshold` 0.5；灰尘：`ToonDustThreshold` 0.4，`ToonDustColor`，`ToonDustAmount` 0.8，`ToonDustRoughness` 0.95；寒冷：`ToonIceThreshold` 0.5，`ToonIceTint`，`ToonIceTintAmount` 0.35，`ToonIceRoughnessScale` 0.25，`ToonFrozenPuddleThreshold` 0.5，`ToonFrozenPuddleColor`，`ToonCrackBrightness` 0.15，`ToonFrostThreshold` 0.45，`ToonFrostColor`，`ToonFrostRoughness` 0.8，`ToonFrostCoverGain` 1，`ToonGlintBrightness` 0.25，`ToonFrostAmount` 0.5，`ToonRimeAmount` 0.9；冰雹：`ToonHailThreshold` 0.5，`ToonHailColor`，`ToonHailRoughness` 0.6，`ToonHailCoverGain` 1，`ToonHailShade` 0.12（冰雹颗粒的阴影月牙） |

天气落在何处（湿润水膜、水洼的凹陷、积雪的覆盖与边缘图案）仍由共享公式决定，因此 CPU 查询与每个材质对它的结果保持一致；参数只改变该处的外观。`DreamWorld.SurfaceLook.Parameters` 会检查演示材质是否以默认值包含每个参数。

<a id="rain-on-it"></a>

## 其上的雨

下雨时（在视图处，`DDW_Weather0`；不在遮蔽下），水洼会泛起涟漪——圆环从雨滴落下的位置向外扩散，雨越大，产生环的单元越多，每个圆环的节奏都相同，以免时域滤波器在其上产生闪烁——尚未浸湿的表面会在雨滴落下的位置显示短暂的湿点。两者都在材质函数中（不使用贴花）；卡通函数将它们绘制为硬边圆环和圆点。雨停后它们也会停止。开销：在测试关卡下雨时，1080p 下基础通道约 0.03 ms。

<a id="hard-and-soft-surfaces"></a>

## 硬表面与软表面

天气函数接受一个可选的 **Softness** 输入：0 表示硬表面（石头、铺装、木材、金属），1 表示软地面（土壤、草地）。湿润的软地面大多只是变暗，几乎不会变光滑（它把水吸了进去），水洼也很淡；演示地形是软的。**水积在哪里**：平坦地面上大小为 *Project Settings ▸ Dream Surface ▸ Water ▸ Puddle Scale*（默认 1.5 m）的小凹陷中，以及地面自身的低洼处——在那里，它比周围低出的范围在 *Low Radius*（3 m）以内，依据风烘焙出的关卡高度（`DSF_GroundLow`；遮挡图的第三个通道）判断，因此烘焙了风地形图的关卡会在真实的谷地和洼地中形成水洼；没有地形图时，则只有那些小凹陷。遮挡图之上的屋顶来自风的运行时地形图（在运行时地形图生效的地方；其他地方用烘焙高度）。某个点旁边的墙体、箱子和柱子不算作它的周围。**雪在哪里变薄**——区域的边界、小雪、融雪——会沿着一个大尺度的图案在数米到数十米范围内破碎（`DSF_SnowEdge`），朝上的面保留雪最久；这些函数在像素周围 5 m 的四个点上读取雪，取样点沿一个最多漂移 10 m 的偏移量分布（`DSM_SnowSoft`），因此区域边界会沿着一条不规则的线在数米范围内渐隐，而不是呈现地图的纹素（`SampleSurface` 读取点本身）。Toon 函数让这条边缘保持硬朗但不规则。关卡高度取每个表面的顶部，因此小道具会在其旁边给地面“盖上屋顶”：在烘焙前，把道具、柱子和窗户标记为对风穿透（`UDreamWindPassThroughComponent` 或其标签）。

它们只读取地图、遮挡（`/DreamDynamicWorld/Surface/...`）和共享集合。水洼聚集和雪变薄所依赖的凹陷图案（`DSF_Hollow`、`DSF_PuddleDepth`、`DSF_SnowEdge`）以及遮挡都在共享头文件中，因此 CPU 查询可以判断某个点是否位于水洼中（`SampleContact` 接受硬表面）。它们的 HLSL 是一个文件 `Shaders/Private/DreamSurfaceMaterial.ush`，由每个函数的自定义节点包含（函数之间互不调用）。演示材质：`M_DreamSurfaceDemo`、`M_DreamSurfaceToonDemo`（一种极简的赛璐珞外观，其高光带跟随粗糙度）、`M_DreamSurfaceTerrainDemo`、`M_DreamGlassDemo`。

<a id="rain-on-glass"></a>

## 玻璃上的雨水

`MF_DreamGlassRain` 根据玻璃板的几何法线求出它自身的坐标轴（水平方向为横向，竖直方向为向上），因此它无需 UV 就能用于任意角度的任意玻璃板。雨滴会弯折法线（其折射与高光）、平滑粗糙度，并让玻璃板稍微不那么通透（不透明度）。它们接收落在玻璃板上的雨水（在遮挡之下没有雨水，与地面相同）以及表面贴图在该处记录的湿度，因此屋檐下的玻璃板保持干燥，雨停后水滴存留的时间与地面水膜一样长。水滴是位置和时间的纯函数（共享头文件中的 `DSF_GlassRain`；`DreamSurface.GlassRain` 在 CPU 上校验它）：不使用贴图，也不使用渲染目标。半透明玻璃材质需要逐像素光照（*Surface ForwardShading*）才能显示水滴的高光。雪会积在朝上倾斜足够的玻璃板上（天窗、挡风玻璃），竖直的玻璃板上则没有。

<a id="vehicle-glass"></a>

## 车辆玻璃

当 **Vehicle Glass** 输入为 1 时，`MF_DreamGlassRain` 在玻璃网格自身的坐标系中读取水滴（按其缩放，因此非均匀缩放的玻璃板仍能保持圆形水滴），所以汽车行驶时水滴会固定在车窗上，并且：

- 空气会推动水（`DSF_GlassFlow`）：当风吹过玻璃板的风速约为 4 m/s 时就会拖动水滴；在竖直玻璃板上，15 m/s 的风能托住一颗水滴抵抗重力（倾斜的挡风玻璃上更早），因此在高速时流动的水滴会爬上挡风玻璃，停留的水滴则拉出条痕并滑落；在侧窗上，风会把它们横向吹动；
- 朝向汽车行进方向的玻璃板会接到更多雨水（`DSF_GlassRainGain`：在 97 km/h 时正面迎雨量为四倍）；
- 雨刷会把它们的弧形区域扫干净（`DSF_WiperSince`、`DSF_WiperClear`：刷片向外摆出再摆回，在两端放缓；在它后面，暴雨中雨水会在约三秒内重新铺上水滴，小雨中更慢，紧贴刷片后方会显示一层薄水膜）；扫过的区域雪会消失，加热器则会将其融化。

车辆上的 **Dream Surface Vehicle Glass** 组件（`UDreamSurfaceVehicleGlassComponent`）通过自定义图元数据 24..30 告诉它的玻璃（拥有者上标记为 `DreamGlass` 的图元，或全部图元）：它移动得多快（其速度，或它移动了多远再加上 *Extra Velocity*：让停着的车看起来像在行驶）、雨刷是否运行（`SetWipers`、*Wiper Period*）以及 *Heater*（速度以每个网格自身的坐标系表示；每次摆动的秒数，0 表示停着；它们开始的时间；加热器）。雨刷在玻璃板上的位置由材质决定（组 *Vehicle Glass*：`WiperPivot`、`WiperPivot2`——网格坐标系中的一个轴心点和刷片长度，0 表示没有——以及 `WiperAngles`，起点和终点，以玻璃板上的角度表示：0 为横向，90 为向上）；`GlassSnowColor` 是雪的。`M_DreamVehicleGlassDemo` 及其实例 `MI_DreamVehicleGlassDemo`（由 Setup 生成，演示挡风玻璃上装有两个雨刷）展示了这一点；展示关卡在布景南侧有两辆车，一辆停着，一辆以 60 km/h 行驶且雨刷运行（导览中的 *Car* 和 *CarGlass* 视图）。`DreamSurface.VehicleGlass` 校验流动、雨水的增益、雨刷以及组件写入的内容。
