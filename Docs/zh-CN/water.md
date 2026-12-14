---
title: 水体
description: 搭建河流、湖泊和海岸，接入船与游泳角色，调整天气、湖冰和镜头效果。
---

`DreamWater` 可以绘制池塘、河流和海洋，让水位和浑浊度随天气变化。要保留已有的水面网格或引擎 Water 插件水体，只需添加[水体组件](#water-levels-and-queries)。下列功能使用插件自带的水面或河流 Actor 和默认材质。除非另有说明，距离用 cm，速度用 cm/s。

| 搭建目标 | 起点 |
|---|---|
| 溪流、急流或河口 | [塑造河床](#shape-the-riverbed)，再[连接水体](#connect-the-water-bodies)。 |
| 船、游泳角色或干燥船舱 | [设置接触和浮力](#ripples-and-buoyancy)，再[选择接触模式](#boats-swimmers-and-dry-spaces)。 |
| 背风湾或结冰的湖面 | 选中水面的 [Coast 组件](#local-wind-and-lake-ice)。 |
| 带潮池和夜间荧光的沙滩 | [设置海洋和海岸](#sea-and-shore)。 |
| 屏幕外倒影或出水镜头水痕 | 在各处相关水面上开启[镜头效果](#reflections-and-water-on-the-lens)。 |
| 在 PIE 里跟随镜头游览 | [预览水体旅程](#preview-the-water-journey) |

<a id="place-a-surface-or-river"></a>

## 放置平面水体或河流

1. 按[设置指南](getting-started/setup.md)放置 `ADreamSky`，它通过 `MPC_DreamDynamicWorld` 为默认材质提供光照和天空颜色。添加 `ADreamWeather` 来驱动风、雨和水位变化。水面网格没有碰撞。放置水体 Actor 时不会修改地形。岸边、水底和碰撞由场景提供。
2. 做池塘时，将 **Dream Water Surface**（`ADreamWaterSurface`）拖到通常水位处。*Extent* 是两个方向的半长，单位为 cm。默认值 (5000, 5000) 生成边长 100 m 的正方形。在 `WaterBody` 上设置 *Depth*，供查询和浮力计算确定水底位置，默认 600 cm。
3. 做河流时，拖入 **Dream Water River**（`ADreamWaterRiver`），沿上游到下游编辑开放样条 `Path`。上下移动控制点的 Z 坐标即可改变当地水位。*Width* 是两岸间的全宽，默认 900 cm。组件缩放为 1 时，把某个控制点的 *Scale Y* 设为 1.5，该处就会加宽到 1350 cm。*Depth* 默认为 240 cm。

至少保留两个不同的控制点，避免闭环、自交和垂直落差。急弯处河道可能收窄。若网格消失，可先放缓转弯或减小宽度。*Grid Spacing* 是目标间距，较大的网格会增大间距，以控制在 65536 个顶点以内。运行时更改形状、间距或材质后，调用一次 `RebuildSurface`。重建会清除局部波纹。

要让泡沫和波纹绕过固定的礁石、桥墩，在河流的 *Flow Obstacles* 里加一项。*Center* 填河流 Actor 的局部 XY 坐标，*Radius* 填水线处的半宽，两者都用 cm，半径范围是 1 到 10000 cm。运行时改完列表后调用一次 `RebuildSurface`。每项都按始终穿过水面的圆柱处理，移动物体请用 `UDreamWaterInteractionComponent`。默认情况下，障碍物只影响画面。开启 *Hydrodynamics* 后，流速和浮力查询也会考虑它们。岩石和桥墩的碰撞需单独设置。

桌面端每条河的局部查找表最多占 1 MiB。系统读取前 1024 项，每个格子最多保留附近四根圆柱，石头很密时可以合并成一个较大的圆。列表为空时无需这张表。

<a id="shape-the-riverbed"></a>

## 塑造河床

1. 在编辑器中选中 **Dream Water River**，开启 *Preview Sections*。青线横跨河道，橙线表示水底，箭头表示水流。箭头从近岸的黄色过渡到远离河岸的绿色。
2. 按样条点顺序逐个添加 *Sections*。可以先设三个断面，全宽依次为 900、480、900，中心水深依次为 180、55、200。*Width* 设为 0 时沿用河宽乘以该点 Y 缩放。*Elevation* 调整相对样条点的高程。*Speed Scale* 乘以 *Flow Speed* 得到该处的速度设定，设为 0 可让该段停流。将 *Bank Shoaling* 从 0 向 1 调高，两岸会逐渐变浅。
3. 要读取已有河床，开启 *Sample Bed*，将对应断面的深度留为 0。系统从样条点向下检测静态碰撞。填入正值深度会覆盖采样结果。修改碰撞后点击 *Refresh Bed Samples*。
4. **按需修改 Landscape。** 先加载整段河道下的地形，让河流和 Landscape 保持直立，Landscape 各轴缩放为正。在关卡编辑器中点击 *Stamp Riverbed Layer*，会新增一个独立的 `Riverbed <Actor 标签>` 高度编辑层。它按地形合并后的高度计算差值，向静态河床抬高或压低地形，在两岸逐渐减弱。原有图层保持不变。预览或重建河流都不会写入地形。

每条河按 ID 记录它在每块 Landscape 上创建的图层。隐藏图层可以对比原来的地形。只要该层还在，即使隐藏或改名，再次点击也不会叠加雕刻或覆盖它。其他河流仍可创建各自的图层。要重做时，请先保留该层上需要的手工修改，撤销本次雕刻或移除该层，等地形更新后再写入。没有生成图层时请查看输出日志。河床只能落在一块符合条件的 Landscape 上。若同时覆盖两块，即使其中一块已经齐平，工具也不会替你选择。目标必须有高度变化、能再创建一个编辑层，且涉及的矩形范围内最多有 4,194,304 个顶点。

湖泊、岛屿和堤坝可以用 *Bed Grid* 提供有符号水深。用 *Local Min* 和 *Local Max* 指定 Actor 局部 XY 矩形，*Size* 每轴至少 2 个点。先沿 X 填完一行，再向下一个 Y 填写。例如 2 × 2 的 `[-100, 100, -100, 100]` 表示西侧（−X）高于通常水位 1 m，东侧（+X）低于通常水位 1 m。矩形内网格会覆盖普通水深。请让可见地形和碰撞与之吻合。运行时批量改动后调用 `RebuildSurface`。床形缓存按网格内容更新，原位改写同一组深度也会重新投影河口。

<a id="connect-the-water-bodies"></a>

## 连接水体

- **水流与急流。** 在河流上开启 *Hydrodynamics*，使用上面的窄浅断面，先试 *Flow Speed* 200 和 *Rapids* 1。为岩石设置一个 *Flow Obstacles* 圆柱，观察迎水面的驻波和石后的回流。将 *Flow Speed* 改为负值，两者会换边。*Rapids* 范围为 0 到 2。
- **漂浮物。** 将树枝世界坐标的副本和本帧时长（秒）传给 `DriftWithWater`，成功后再应用返回的位置。开启 *Hydrodynamics* 后，树枝能沿石头边缘滑过，在石后短暂回旋，再向两侧较快的水流漂移。这个修正只用于漂浮物运动。用 `QueryHydro` 可读取叠加周期波浪前的实际水流、静水位、水底、波速和白水强度。两种调用都要检查返回值。遇到干区边界时漂移会中断，坐标可能已更新到最后一个有效子步。单次时长超过 2 s 会被拒绝。其他场景物体的碰撞需要自行处理。
- **长尾波。** 在各个接收扰动的水面上开启 *Interactive* 和 *Hydrodynamics*。边长 48 m 的粗网格把长波传出边长 12 m 的接触区。水深影响波速，露出的地面阻断传播。河流断面的 *Bank Reflection* 或底床网格的 *Reflection* 可按材质设置，沙地接近 0，岩石接近 1。各水面分别计算局部传播。
- **河口。** 将河流末端伸入湖面或海面的矩形范围，在河流上将 *Confluence Target* 设为该水面。源头接湖时使用 *Inlet Target*。先对齐交界处水位，将 *Confluence Length* 或 *Inlet Length* 设为 700。接近矩形边缘时，水位、水底、流速、浑浊度和背景波浪会逐步过渡到目标水体。接收水面只接管矩形内实际淹水的部分。退潮露底时，仍有水的河道可以接管。河道其余部分请置于矩形之外。目标须是同一世界中仍有水的平面水体。在同一世界坐标调用 `FindWaterAt`。若返回组件的 Owner 是 `ADreamWaterSurface`，再对它调用 `SampleWater`。各水体分别记录尾波历史。

<a id="add-a-waterfall"></a>

## 添加瀑布

把 **Dream Waterfall**（`ADreamWaterfall`）放在瀑布顶缘，让局部 +X 朝向下游。*Width* 填顶缘宽度，*Drop* 填到水潭的大致落差。将下方水面指定为 *Basin* 并在该水面开启 *Interactive*。用 `GetLandingPoint` 检查落点是否位于潭内。

未设接收潭时使用手工落差。指定潭面后，校正后的落点要能接触有效水柱。落点越岸、潭水退干或冰层达到承载阈值时可保留空中水帘，停止潭面水雾和冲量，岩石余湿逐渐衰减。潭面淹过崖口时水帘也会消失。退水后需等新水落到潭面，才会恢复冲击。

*Upstream* 留空时采用 *Lip Speed*，默认 210。指定上游后，水面需覆盖顶缘后方 15 cm 的采样点，且向局部 +X 供水。水位接近顶缘时水帘会变薄，允许 2–18 cm 的波动。水位继续降低、顶缘埋在河床中、冰层达到承载阈值或水流反向都会断流。*Flow*、*Impact* 和 *Mist* 的范围均为 0 到 2。将 *Flow* 设为 0 后，已落下的水帘和潭面余波会继续消退。可用 `GetRockWetness` 驱动岩石材质，或在世界坐标处调用 `MistAt` 查询雾量。

<a id="waves-and-underwater-views"></a>

## 波浪和水下视野

用 *Wave Height*（cm）、*Wavelength Scale* 和 *Wave Heading*（局部角度）设置涌浪。*Flow Speed*（cm/s）沿平面水体的局部 X 轴（默认 0）或河流样条方向（默认 95），负数表示反向。*Weather Influence* 控制 Actor 原点处的风雨对波浪和雨滴涟漪的影响。设为 0 可关闭这些影响，另用 *Hold* 固定水位和浑浊度。`SetWaveTime(12, true)` 将波浪定格在 12 s，`SetWaveTime(12, false)` 从该时刻继续。世界时钟独立运行。涌浪使用双精度时钟，CPU 和 GPU 的相位周期均为 2048 s。

默认材质位于 `/DreamDynamicWorld/Water/`，包括双面半透明水面 `M_DreamWaterSurface` 和水下后处理 `M_DreamImmersion`。用 *Detail* 调整细小波纹，*Foam* 调整接触处泡沫，*Refraction* 调整折射变形，*Caustics* 调整从水面上下看到的流动光斑。*Absorption* 和 *Scattering* 是每米的线性 RGB 吸收和散射系数。浑浊度会改变水下能见距离。

湖泊默认偏清蓝，河流偏青绿。阳光到达水底后再折回镜头，两段光路各自衰减。远处细波逐渐转成表面粗糙度。镜头穿水时，每个视图在水线附近独立折弯画面。船后的气泡单独扩散和消退，和尾波高度分开计算。

*Scene Reflections* 和 *Trace Refraction* 默认开启，在桌面延迟渲染下使用当前视图。反射未命中时，水上默认取天空颜色，水下先尝试采样附近的水底，缺少采样时用水体颜色。移动端 `ES3_1` 使用场景深度估算水中光程，按视角混合天空反光、随水流移动的短波和日光。若开启 *Underwater* 和 *Scene Reflections*，浸水后处理会在水线附近和水下全反射区域尝试采样同一视口内的景物。离开水线的普通水面仅反射天空，移动端不采集水底贴图。请在目标设备上检查深度读取和后处理效果。

开启 *Scene Reflections* 和 *Underwater* 后，镜头贴近水面或入水时可触发 512 × 512 的水底俯拍，每个启用采集的水面占 2 MiB。白天还会用 256 × 256 的日光深度图（0.25 MiB）让不透明物体遮挡水下光束。用 `DreamWater.SunProbe 0` 关闭这层遮挡，或用 `DreamWater.BedProbe 0` 关闭两张图。设回 1 即可恢复。采集宽度为 20.48 m。常规模式按世界模拟时间更新，静止时每两秒一次，移动时最高每秒五次，移动阴影可能滞后。电影模式（`DreamWorld.CinematicMode 1`）下，有水下采集请求时逐帧跟随镜头，日间最多额外渲染两次正交视图。分屏玩家共享世界空间贴图，超出范围的玩家仍有独立的屏幕追踪和水体颜色。俯拍无法还原悬挑物下方的细节。

*Underwater* 默认开启。分屏时每个视图独立计算水线和水下光束。观察水下效果时，将镜头移到岸线以内、水底以上。水体重叠时优先选取已淹没镜头的水体，再按静水面距离取最近的一个。水下视野按镜头附近的坡度和岸线方向估算，急弯远端的边界可能有偏差。

<a id="reflections-and-water-on-the-lens"></a>

## 倒影与出水镜头水痕

要让近处树木和桥梁离开画面后仍有倒影，请保持 *Scene Reflections* 开启，再开启 *Local Reflections*，沿平静水面横移镜头观察。此功能需要 SM5 或以上的桌面延迟渲染。每个世界最多为两个水面采集局部倒影，各视图共用该水面的采集结果。视场角为 124°，最远 240 m。超出范围或被遮挡的物体可能消失，运动物体可能滞后。建议先用不透明景物对照。

要观察出水水痕，在水面上开启 *Underwater* 和 *Exit Lens*，使用支持 SM5 或以上并开启后处理的玩家视图。让镜头沉入水面以下至少 2 cm，保持浸水至少 0.09 s，再连续升到水面以上至少 1.5 cm。挂水量受浸水深度、出水速度和镜头俯仰角影响。先用 *Exit Lens Strength* 1（0 关闭）和 *Exit Lens Seconds* 4（范围 0.25–10）。各视图按游戏时间独立退水，冻结波浪时钟后仍会退水。

再次下潜会清除水膜。切镜头、大幅瞬移或视图采样间隔超过 0.5 s 会重置历史。横向离开水体范围或进入干燥船舱不会触发新水痕。对比两次拍摄时，每次都要保留连续的入水和出水过程。

`DreamWater.LocalReflections` 和 `DreamWater.ExitLens` 分别控制两项效果，仍需开启 Actor 上的对应选项。设为 `0` 关闭，`1` 使用常规反射或轻量水痕，`2` 使用高质量反射或完整水痕，`-1` 跟随 *Sky* 质量。自动模式下，天空质量 0 关闭局部反射，1–2 使用常规反射，3 及以上使用高质量反射。水痕在 0–1 使用轻量版，2 及以上使用完整版。

录制移动镜头时，可单独设置 `DreamWater.LocalReflections 3`。每帧更新至多两个入选水体的高质量倒影，减少转向或贴水跟拍时的间歇跳变。这个档位会增加场景绘制开销，自动档不会选中它。拍完可设回 `-1`。

<a id="ripples-and-buoyancy"></a>

## 波纹与浮力

- 在蓝图中对水面调用 `SplashAt`，传入世界坐标、半径（默认 32 cm）和强度（默认 4 cm）。它按 XY 投影到水面。传入的 XYZ 和水面投影点只要有一处在干区内，就不会激起水花。可承重的冰层也会阻止水花。*Interactive* 默认开启。`ClearRipples` 清除尾波并保留涌浪。
- 将 **Dream Water Interaction**（`UDreamWaterInteractionComponent`）挂到脚部插槽、车轮或船体吃水线附近。*Ripples* 默认开启，*Buoyancy* 默认关闭。根据物体相对水流的运动调整 *Splash Strength* 和 *Wake Spacing*。用 `IsInWater` 判断是否入水，用 `GetImmersion` 读取处于动态水面和水底之间的球体体积占比（0..1）。河湖相交时，每个球在实际相交的水柱中选择静水面最近的那一层。两层重叠的部分只计算一次。公开查询 `FindWaterAt` 保持原来的规则，按最近静水面返回水体。
- 做船时，在船体上开启 *Simulate Physics*，在它的一个交互子组件上开启 *Buoyancy*。将 *Pontoons* 中默认的一个球改为四个互不重叠的球，分布在船头和船尾两侧。最多计算八个。*Offset* 是局部偏移，*Radius* 是世界半径，单位为 cm。半径 25 cm 的球完全浸没时可排开约 65 kg 淡水。按船体质量预留足够的排水量。调整布局后调用 `ResetInteraction`。

浮力和阻力只在拥有该 Actor 权威（Authority）的一端作用于同一 Actor 上最近的物理模拟父组件。两者跟随涌浪和水流，忽略局部尾波。专用服务器跳过自动波纹。各视图共用每个水面至多四块边长 12 m 的局部波纹区域。邻近扰动共用一块，第五处远距离扰动会复用最久未受扰动的区域。连续 7 s 没有新扰动的区域会失效，波纹不会写入快照。

<a id="boats-swimmers-and-dry-spaces"></a>

## 船、游泳角色与干区

分别在各个 **Dream Water Interaction** 上选择 *Contact Mode*。保留 *Automatic* 可沿用原有球体响应。确保 *Ripples* 已开启，接收水面也已开启 *Interactive*。

| 模式 | 放置与检查 |
|---|---|
| *Hull* | 选用带船头、船尾浮力球的船体交互组件。横过水流转弯，观察两舷尾波的差异，再停船观察飞沫回落。 |
| *Paddle* | 给桨叶单独挂一个交互组件，保持浮力关闭。让桨叶划过水面产生扰动。 |
| *Foot* | 左右脚插槽各挂一个组件。让球体贴合鞋底，落脚时产生一次主波。 |
| *Hand*、*Torso* | 手部采样跟随手部动画，躯干使用较大的采样球。涉水和游泳的切换由角色控制器处理。 |

`GetContactWater` 返回排水量最大的采样球所在位置的水柱深度和水流速度。用 `GetImmersion` 读取浸没比例。绑定 `OnDisturbance` 可在接触生效时播放声音。事件提供水面、世界坐标、类型、强度和入水标记。此时再调一次 `SplashAt` 会重复施加扰动。瞬移后调用 `ResetInteraction`。

需要区分左右脚时，可以在同一个组件上绑定 `OnWaterContact`，展开 `FDreamWaterContactRecord`。其中包括来源组件、接收水体、从 0 开始的采样球序号、类型、游戏时间（秒）、世界坐标（cm）和相对水速（cm/s）。半径和请求波高 `ImpulseCm` 均为分配到网格前的厘米数。推动刚体时需另算物理冲量。`bEntry` 表示入水，`bRippleApplied` 表示已写入本地波场。开启扰动并允许水体交互时，专用服务器可以向监听者报告接触，无需写入视觉波场。事件仅在本机分发。可视端同时绑定两个事件时，原扰动事件先触发，同一音效只需选一处播放。专服只派发 `OnWaterContact`，不会触发 `OnDisturbance` 或增加 `GetSplashCount()`。每个组件每步最多检查前 8 个采样球，接收至多 4 条主扰动。

要观察腾空的飞沫，请在接收扰动的水面上将 *Foam* 设为正值，使用 SM5 或以上，在行进的船体旁对比 `DreamWater.Spray 0` 和 `DreamWater.Spray 1`。这个开关控制空中的水片和水滴。关闭后，船体尾波和飞沫落下时的小涟漪仍能继续。

做干燥船舱时，在船体所属的同一 Actor 上添加 **Dream Water Dry Volume**（`UDreamWaterDryVolumeComponent`）。将局部 *Extent* 设为舱内各轴尺寸的一半，确保船体摇摆时仍覆盖水线。开启 *Hull Interior*，保留本船浮力和船体采样。船舱请关闭 *Drain Ground*。固定洞室则将盒子附着到房间，关闭 *Hull Interior*。

在水线下的舱壁两侧分别用水体子系统的 `IsDryAt` 检查。干区盒跟随组件变换，按实际 XYZ 排水。只有盒子与水面相交的部分会裁掉水面，完全潜没的洞室上方仍能有水。自带材质会跳过盒内接收面的焦散，从水下视线中扣除经过空气的长度。多个盒子重叠的部分只扣一次。墙体、玻璃和碰撞由场景提供。

固定房间还需要从[地表洪水](#floods-on-the-surfaces)中排除时，开启 *Drain Ground*。水体子系统的 `IsGroundDry` 只检查开启该选项的干区盒。

<a id="local-wind-and-lake-ice"></a>

## 局部风与湖冰

选中水体 Actor 上的 **Coast** 组件。*Region Center* 和 *Region Extent* 分别表示精细区域在局部 XY 中的中心和半长。将主要活动范围留在边缘渐隐带以内。*Resolution* 是每轴采样数，范围为 32 到 256。单位缩放下，默认半长 5500、每轴 96 点，单格宽约 1.15 m。狭窄区域可以缩小覆盖范围或提高分辨率。

- **局部风。** 开启 *Local Wind*，由 DreamWind 提供风场。若风系统关闭，则使用 DreamWeather。在桥下添加一项 *Shelters*，填入局部 *Center*，先设 *Radius* 425、*Exposure* 0.15。起风时与开阔湖面比较。*Wind Response* 以秒计，默认 1.6。调低水面上的 *Weather Influence* 后，局部风仍单独生效。
- **冻融。** 开启 *Lake Ice*。用 *Initial Ice* 设置平静浅湾的起始冰厚，急流处仍可能保留开水带。*Climate Hours Per Second* 保持 0、*Temperature Override* 保持 −1000 时，冰层跟随世界时钟和天气。快速预览时，先调用 `AdvanceClimate(18, -18, 0.6)` 推进 18 小时严寒降雪，再用 `AdvanceClimate(32, 17, 0)` 观察融化。三个参数依次是小时数、气温（°C）和降雪强度（0 到 1）。每次最多推进 720 小时。
- **玩法。** 在世界坐标处用 `SampleWater` 或 `SampleCoast` 读取 *Ice Thickness* 和 *Load Bearing*。*Bearing Thickness* 默认 14 cm。该阈值提供玩法标记。若角色需要站上冰面，请在游戏中另配碰撞和移动规则。

<a id="sea-and-shore"></a>

## 海洋与海岸

下面以水平放置、单位缩放的 **Dream Water Surface** 为例，海水位于局部 +X 一侧，近岸靠近 Actor 原点。

1. 将 *Extent* 设为 (250000, 250000)，得到边长 5 km 的正方形水面。在 **Coast** 上开启 *Ocean*，将 *Region Center* 留在 (0, 0)，设置 *Region Extent* (5500, 5500)、*Resolution* 192。*Ocean Near Radius*（6500）让主要活动区域的顶点更密。海面外边界固定，请在预定的最高机位检查远端。运行时改变海面网格或精细区中心后调用 `RebuildSurface`。
2. 将 Actor 的 *Wave Heading* 设为 170°，让浪向岸边推进。在 **Coast** 上将 *Swell Height* 设为 32、*Swell Length* 设为 3900。这组长涌浪会叠加到 Actor 的 *Wave Height* 上。要快速观察潮汐，可设 *Tide Range* 27、*Tide Period* 64。前者表示相对平均水位单侧涨落的厘米数，后者按波浪时钟的秒数计。*Tide Phase* 用角度。
3. 按局部 Y 递增的顺序添加 *Shore* 点。可以先填 (0, −4000)、(0, 0)、(350, 4000)。前两点用 *Slope* 0.085 和 *Hardness* 0.08 表现沙滩，第三点用 0.45 和 0.95 表现礁岸。背风湾可调低 *Exposure*。该剖面在每个 Y 上只定义一个岸线位置，并覆盖普通底床。其他形状可用独立水面或有符号的 *Bed Grid*。
4. 在 *Pools* 中添加潮池，中心为 (−180, −1300)，*Radius* 235、*Floor* −25、*Sill* 12、*Initial Level* 8。高度都相对通常水位。将 *Mouth Heading* 设为 0° 使池口朝向 +X，*Exchange Time* 设为 1.25 s。观察涨潮越过池口和退潮后池内留水。`GetPoolLevel(0)` 返回首个潮池的水位。

**精细区以外。** 只使用岸线或潮池的独立水面，在整个海面上保留静态干湿边界。通常沿岸线的局部 Y 方向查一行 2,048 个样本，约占 16 KiB。最短控制点间隔小于八个采样间距时，自动改用完整控制点和切线求三次曲线，避免漏掉狭窄岬角。超出首尾的部分按端点的 X 坐标延伸。超出局部网格的池底和池口另存描述数据，每行最多 1,024 个。将需要看清破浪、冲刷、蓄水与退水细节的区域放在 *Region Extent* 内。对短急弯和航道边界，请同时对照 `ShoreHeight` 检查实际岸形。

**湿沙与退水。** 在每个世界 XY 位置调用 `Coast.ShoreHeight`，用返回的原始水底世界 Z 铺设岸坡网格。使用自带的 `M_DreamRiverbed` 时，将通常水位的世界 Z 写入 UV0.x，沙地顶点色的 Alpha 设为 1。创建动态材质实例并应用到网格，在重建水面后调用 **Coast** 的 `Bind`，传入该实例。移动精细区域或替换纹理后重新绑定。*Sand Depth* 限制临时冲刷和沉积的幅度，设为 0 可固定底床。`SampleCoast` 可读出湿线、残沫、积水、悬沙和底床偏移。源网格、碰撞和 Landscape 保持原形。

**夜间荧光。** 在海面的 **Coast** 上开启 *Bioluminescence*。先试 *Bay Center* (1400, −1300)、*Bay Radius* 1750、*Glow Gain* 2.25。夜间在湾内划桨或调用 `SplashAt`，从水下观察气泡，再等尾迹消散。持续破浪可让近岸一带保持发光。*Night Override* 设为 −1 时跟随太阳高度，1 强制夜间响应，0 关闭响应。这个选项不会改变场景照明。

在 **Coast** 上调用 `ResetHistory` 可恢复初始冰量、池内水位和洁净沙面。Actor 名称一致、区域布局兼容时，世界快照可恢复岸滩和冰层历史。瞬时飞沫和荧光事件不写入快照。

有 `Shore` 剖面的岸线可用 `ShoreDetails` 添加石块、贝壳和浅脚印。每项填写局部 XY 中心、两轴半径和带符号的 `Rise`，单位 cm。贝壳可先试半径 (13, 16)、高度 6，脚印可试 (13, 5)、高度 −2.5。水床与河口共用这些起伏。开启水面的 *Hydrodynamics* 和 *Interactive*，保持波浪时钟运行，越过凸起的水流会在两侧激起小波。负值只刻出凹槽。`ShoreHeight` 返回岸坡和潮池的基础床高，不含 `ShoreDetails` 和动态 `SandOffset`。可见网格和碰撞需自行对齐，角色行走不会自动改写此数组。

<a id="water-levels-and-queries"></a>

## 水位与查询

两种 Actor 都自带 **Dream Water Body**（`UDreamWaterBodyComponent`）。请保持其 *Move Owner* 和组件上的 *Caustics* 关闭。要沿用已有的水面渲染，可以单独将组件放在池塘网格、湖泊或引擎水体的通常水面处，使用相同的天气模型和可选的[焦散贴花](#caustics)。

- 独立组件的放置高度是**通常水位**。*Extent* 是矩形的两条半长，矩形随组件的偏航角旋转。*Depth* 决定水底在通常水位以下多深。
- **水位**是一个水桶（*Rules*）：天气在其上的降雨（此处为 `SampleWeather`，满雨时 *Rain At Full* 毫米每小时）落在水面上，以及落在其周围水面的 *Catchment Ratio* 倍面积上，并汇入其中；上涨的部分会经其出口排回，每 *Drain Hours* 排掉一半；下降的部分会由地下水回填，每 *Refill Hours* 回填一半（很慢：一段干旱会把它抽低）；温暖晴朗的日子会蒸发 *Evaporation Per Day*（在 20 C 及以上，-5 C 以下不蒸发，满云时蒸发三分之一）；它保持在通常水位以上 *Max Rise* 和以下 *Max Drop* 的范围内。使用默认值时，一小时的满雨会使池塘上涨约 16 cm，而一整天的满雨会把它灌到池沿；
- **浑浊度**，0 为清澈，1 为所能达到的最浑浊程度：降雨每使它上涨 1 cm，就按 *Turbidity Per Cm* 使其变浑浊，泥沙每 *Clear Hours* 沉降一半；
- **分段**：低（低于 *Low Below*）、正常、高（高于 *High Above*）、溢出（达到 *Max Rise*），每个边界都有几 cm 的余量；`OnBandChanged`（蓝图）和 `OnBandChangedNative`（C++）会在它移动到另一段时发出通知；
- 它提供的内容：`GetLevelOffset`（相对通常水位的 cm 值）、`GetSurfaceHeight`、`GetBaseHeight`、`GetBottomHeight`、`GetTurbidity`、`GetBand`、`GetState` / `SetState`（手动设置水位；*Hold* 会将其保持在该处）、`Covers`、`GetDepthBelowSurface`。*Move Owner* 会随水位抬升它所在的 Actor（池塘的网格会随之升降）。

每个天气帧中，`UDreamWaterSubsystem` 按世界时间推进水位和浑浊度，每步最多 15 分钟。时钟向前跳跃后，按当前天气最多结算 48 小时。世界快照（`FDreamWorldSnapshot`）按 Actor 名和组件名保存和恢复这些值。多个水体覆盖同一 XY 时，`FindWaterAt` 选择静水面最近的一个。`GetViewWater` 返回写入 `DDW_Water` 的数据。

| | |
|---|---|
| x | 当地静水面高度（世界 cm；无水体时为 -1e6） |
| y | 其浑浊度，0..1 |
| z | 视图在其水面下的深度（cm；在水面以上或水底以下时为 0） |
| w | 其水位相对于通常水位的变化（cm） |

查询点在水面以上时，`FindWaterAt` 也能返回水体。对于有坡度的河流，无位置参数的高度函数以组件原点为准。用 `GetDepthBelowSurface` 查询世界坐标处的静水浸没深度（水面以上或水底以下为 0），或在 C++ 中用 `QueryHeightsAt` 同时读取当地水面和水底高度。`GetViewWater` 和 `DDW_Water` 共用一个视图的数据。分屏时请分别查询各个镜头的位置。

要查询动态水面，调用 Actor 的 `SampleWater`。返回的 `FDreamWaterSample` 包含水面高度、水底高度、法线、速度、浑浊度和到岸边的距离。`Submersion` 是水面高度减去查询点 Z 的值，单位为 cm，点在水底以下也按此计算。查询点在水体范围外、干区盒内或露出水面的地面上时，调用返回 false。使用底床网格、岸线或潮池时，`QueryHydro` 判定静水位下无水的位置仍可能被浪头覆盖。整个水面干涸时会隐藏网格并清除波纹。

`DreamWater.Bodies [offset cm [turbidity] | hold | release]` 列出各水体的水位、分段、浑浊度和降雨。带参数时会作用于**所有**水体。`DreamWater.Model` 检查降雨、溢出、排水、泥沙沉降、干旱和分段。`DreamWater.Body` 检查稳定降雨中池塘的分段通知、移动、查询和快照。

<a id="caustics"></a>

## 焦散

开启 *Caustics* 后，独立水体组件用 `M_DreamWaterCaustics` 贴花将太阳焦散投到水底、池壁和水下物体上。启用的干区盒内不接收焦散，即使 *Drain Ground* 关闭也有效。贴花从水面略上方延伸到水底以下，只写入自发光，保留接收面的原有材质。引擎会将自发光乘以贴花不透明度，因此这里的不透明度为 1。

两层移动光纹受缓慢的涌浪弯曲，按深度沿光照方向偏移。*Caustic Size* 控制横向尺寸，*Caustic Speed* 控制移动速度。亮度由 `DDW_MainLight` 的主光源颜色、照度和 *Caustic Strength* 共同决定，随深度按 *Caustic Fade Depth* 衰减。水越浑浊、太阳越低，光纹越暗。靠近水面时光纹逐渐消失。

可以透过清澈的水面（如演示中的半透明材质 `M_DreamWaterClearDemo`）或从水下观察光纹。贴花不检测阴影，池壁投下的阴影中也可能出现光纹。水位变化达到 0.5 cm 时贴花会跟随移动。运行时更改贴花开关或光纹参数后，可以调用 `SetState(GetState())` 立即刷新外观。

水对蓝光的折射比红光更强。焦散线因此带有浅淡的冷暖色边，水越深，色边越宽。`DSF_CausticSplit`（位于 `Shaders/Shared/DreamSurfaceShared.h`）根据红、绿、蓝三色的折射方向和深度计算分离量。太阳在正上方时没有横向偏移，仍保留折射率差乘以深度的一半，近似不同颜色的聚焦深度差。*Caustic Dispersion* 控制红蓝折射率差，默认 0.03，约为实际水体的六倍，设为 0 得到白色光线。仅在焦散线附近计算另外两个通道。`DreamSurface.Dispersion.Caustics` 检查色散，`DreamWater.Body` 检查贴花是否收到参数。

展示关卡里有两个：池塘（其网格随水位升降，并向外延伸到岸下，因此上涨的水会漫过凹地的两侧并汇入下一个凹地；其池沿高 30 cm）和一个在阳光下的高架清水水池，焦散投射在其池底、池壁和一块石头上。强制导览会在正午拍摄水池，然后拍摄干燥的池塘、降雨六小时后（达到池沿、浑浊）的池塘以及干燥一天后的池塘（`Caustics`、观察色散的 `Caustics_Close`、`PondDry`、`PondRain`、`PondAfter`）。

<a id="floods-on-the-surfaces"></a>

## 地表洪水

洪水历史和表面图每步共用八个矩形。先记录独立水体组件，再记录平面水体，剩余名额由各条河流分配。每段河道用两岸以内的矩形和该段最低水位表示。弯道、陡坡和其他水体占用的名额都可能让淹没遮罩出现空缺。直接在河流 Actor 上查询时仍使用完整河道。

启用 *Drain Ground* 的有效干区盒单独记录，不占八个水体矩形的名额。DreamSurface 按每一步记录的盒子检测地面位置，历史查询使用传入的 XYZ，地表贴图使用地形高度。盒内不再计入洪水和随洪水带来的浑浊度。已有的湿痕和淤泥仍会逐渐消退。干区盒不会遮挡雨雪。

当记录中的水位高出地面时，表面就处于水下（DreamSurface，`DSF_FloodWater` / `DSF_StepFlood` 位于 `DreamSurfaceShared.h`，CPU 与表面贴图同样如此）：水膜与凹坑被充满，积雪、尘土与冰雹随水消失。表面记忆的每一步都会记录水体当时的状态（它们的面积、偏航、水面与浑浊度；本次会话从未见过的步骤则按它们现在的样子处理），因此洪水像任何天气一样被累积：水退去后地面仍然潮湿，凹陷处积满，并像湿地面那样逐渐变干——湿地痕迹比洪水本身还要多留存数小时。泥泞的洪水会留下淤泥（状态的 `Silt`，S3.z；`Flooded` 是 S3.y）：水还在时它不断累积（最泥泞的情况下六小时即满），水退去后它沉入地面（每两天减半），并在雨中被冲刷掉（一场完整的雨四小时内将其冲净）。表面材质在天气的各层之下显示它——颜色朝 *Silt Color* 靠拢，幅度由 *Silt Amount* 决定（淤泥达到一半即完全生效），粗糙度朝 *Silt Roughness* 靠拢，作用于朝上的面，成片地变薄——因此地面潮湿时它是深色的湿泥，之后则是一层浅色的干泥硬壳。表面查询会用查询点与这些记录做比较。表面图从运行时地形风图获取地面高度，没有地表数据的地方不会发生洪水。风系统会略过带水体组件的物体，从而记录水底的高度。`DreamSurface.At x y z` 打印某一点的状态，`DreamSurface.SaveMaps` 叠加洪水（淹没为红色，淤泥为绿色）。强制巡览会在水退去几小时后拍摄池塘的淹没环带（`PondReceded`）。`DreamSurface.Flood` 检查它在水下、离开水面、变干以及淤泥残留的情况。

<a id="driving-the-engines-water-plugin"></a>

## 驱动引擎的 Water 插件

DreamWater 不依赖 Water 插件；在你的项目中根据偏移量驱动它的水体（用蓝图或 Dream Water Body 旁边的一个小组件）：

- **湖泊或海洋**（`AWaterBodyLake`、`AWaterBodyOcean`）：将水体 Actor 从摆放高度向上移动 `GetLevelOffset()`（或在水体 Actor 自身上设置 Dream Water Body 的 *Move Owner*）；它所拍打的岸线会跟随该 Actor；
- **河流**（`AWaterBodyRiver`）：按偏移量抬高其样条点（`USplineComponent::SetLocationAtSplinePoint`，保持每个点的摆放高度），如果希望两端岸线固定，则抬高中段最多；
- UE 5.8 中 `UpdateAll` 与 `MarkForRebuild` 是 C++ 接口，蓝图项目需要用自己的组件或函数库封装。修改水体后，必须通知渲染它的 Water Zone（`UWaterBodyComponent::UpdateAll` 或 `AWaterZone::MarkForRebuild`）：这会重绘该区域的纹理，因此要在水位移动了几 cm 时再做，而不是每帧都做（水位是在数分钟的游戏时间内移动的；`OnBandChanged` 或几 cm 的变化是个好时机）；
- 浑浊度由水材质来呈现：将 `GetTurbidity()`（或在视图所在位置用 `DDW_Water.y`）输入到它的吸收或散射颜色中。

<a id="preview-the-water-journey"></a>

## 预览水体旅程

在独立的 PIE 会话或编辑器构建的本地游戏世界中打开控制台。需要玩家控制器、自带的 `M_DreamRiverbed` 材质，以及 (0, 0, 12000) cm 附近的可用空间。请在关卡中放置天空和天气 Actor，以便观察日照与阵雨。镜头沿 180 s 的路线从融冰的湖面顺流而下，经过瀑布、游泳角色和船，最后抵达海滩和发光的海湾。录制视频需另用录制工具。打包游戏和专用服务器不提供此命令。

| 控制台命令 | 作用 |
|---|---|
| `DreamWater.Journey build [秒]` | 替换临时场景，在指定时间停住镜头，默认 0 s。 |
| `DreamWater.Journey hold [秒]` | 停在当前镜头或跳到指定时间。水体和其他模拟继续运行。 |
| `DreamWater.Journey play [秒] [倍率]` | 开始或继续播放。时间限制在 0–180 s，倍率限制在 0.05–8 倍，每次调用默认 1 倍。 |
| `DreamWater.Journey glow 0` 或 `glow 1` | 在现有旅程中关闭或恢复海湾发光。白天仍然受日照限制。 |
| `DreamWater.Journey flow 0` 至 `flow 2` | 改变旅程中瀑口的供水量，默认 1。设为 0 后，已离开顶缘的水继续落入潭中。 |
| `DreamWater.Journey cycle wade hold`，再 `DreamWater.Journey cycle go` | 所有 `cycle` 附片都要求单机 `NM_Standalone`。用 `cycle go` 继续附片，普通 `play`、`hold` 会切回主旅程。25 秒近拍覆盖小跑入水、停步、游泳、转身和上岸。结束后用 `DreamWater.Journey status` 检查扰动计数和支撑脚漂移。 |
| `DreamWater.Journey cycle ice`、`tide`、`flood` 或 `bay` | 仅限独立测试世界。固定机位观察湖冰冻结与融解、潮池涨退、降雨涨水或桨下荧光。前三项加速环境时间。洪水演示会先预热 49.5 个游戏小时，改变当前世界的天气与地表历史，请在独立 `-game` 进程使用。末尾加 `hold` 可等预热后用 `DreamWater.Journey cycle go` 开始。`status` 打印测点数据。 |
| `DreamWater.Journey status` | 旅程存在时，在输出日志中查看进度、镜头坐标、时刻、瀑布落点、岩石湿度、潮池水位和接触数据。 |
| `DreamWater.Journey split [偏移秒数]` | 在仅有一位本地玩家的单机游戏中增加临时对照玩家。默认晚 5 秒跟随同一条路线，共享同一世界的时间和水面。 |
| `DreamWater.Journey solo` | 仅移除对照玩家与相机。 |
| `DreamWater.Journey clear` | 移除临时场景、对照玩家和镜头，解除对视角和环境的接管。 |

分屏检查时依次输入 `DreamWater.Journey build 105`、`DreamWater.Journey split -5`、`DreamWater.Journey play 105`，两位玩家会先后破水。分屏布局沿用游戏设置。独立演示的单镜头无需执行 `split`。

单独输入 `DreamWater.Journey` 即可播放。`hold` 和 `play` 都能在场景尚未创建时直接建立场景，此时省略时间就从 0 s 开始。用 `DreamWater.Journey play 17 0.5` 慢放树枝绕石的过程。用 `DreamWater.Journey hold 102` 从水下查看玻璃后方的干燥石阶。要观察[出水水痕](#reflections-and-water-on-the-lens)，执行 `DreamWater.Journey play 87 1`，连续看完下潜和约 108 s 的出水过程。直接跳到水面以上会错过穿越水线的过程。

跳转会更新镜头、脚本控制的角色和光照，无法重现途中的每一道波纹、湿痕和镜头水膜。要从新场景开始，先输入 `DreamWater.Journey build 0`，再输入 `DreamWater.Journey play`。到 180 s 时会停在最后一个镜头，直到重播或清除。

**结束时执行 `DreamWater.Journey clear`。** 旅程使用第一位玩家的镜头，暂停 DreamWorld 时钟的正常推进，主动设置时刻、月球位置和天气。清除时会恢复原先的时间与月球设置，移除旅程自己的暂停请求。先前强制指定的天气预设仍有效时会恢复该预设，否则解除强制天气。只有旧视角目标仍有效、玩家仍在使用旅程镜头时，才会切回旧视角。模拟历史、中断的过渡和自行修改的控制台设置不在还原范围内。旅程与 `DreamWater.Study` 共用临时场景，在同一世界中创建或清除任一场景都会移除另一个。命令不会保存地图。

<a id="editor-study-and-checks"></a>

## 编辑器示例与检查

在编辑器构建的 PIE 或游戏世界中运行以下控制台命令。`DreamWater.Study lake` 或 `DreamWater.Study river` 会替换上一处临时场景，位置在 (0, 0, 12000) cm。将镜头移到这里。场景使用 `M_DreamRiverbed` 和当前关卡的天空。打包后的游戏不提供此命令。

| 在临时场景中尝试 | 观察内容 |
|---|---|
| `DreamWater.Study river` 再执行 `DreamWater.Study set Speed=255 Obstacles=1` | 在石头旁执行 `DreamWater.Study set Obstacles=0` 对比表面绕流。用 `Speed=-112` 观察反向水流。 |
| `DreamWater.Study set Hydro=1` 或 `DreamWater.Study set Hydro=0` | 切换水动力会重建水面并清除尾波。请先切换，再激起水花或放船。`Obstacles` 单独用于材质对比。 |
| `DreamWater.Study set AbsorbR=0.76 ScatterG=0.174` | 调整红光吸收和绿光散射。两种参数都可用 R、G、B 后缀。 |
| `DreamWater.Study lake` 再执行 `DreamWater.Study set Time=12 Freeze=1 Caustics=0` | 定格波浪后穿过水线，用 `DreamWater.Study set Caustics=1` 对比焦散。 |
| `DreamWater.Study set Freeze=0` 再执行 `DreamWater.Study splash 0 0 32 4` | 在指定的世界坐标 X、Y（cm）处观察涟漪。 |
| `DreamWater.Study boat 200` 再执行 `DreamWater.Study boat status` | 以 200 cm/s 的初速放船，在日志中读取位置、速度、质量、浸没比例和扰动次数。 |
| `DreamWater.Study boat off` 或 `DreamWater.Study clear` | 移除船或清除整个临时场景。 |

可用 `CsvProfile FRAMES=180` 采集当前场景的开销。CSV 中 `DreamWater/SurfaceTick` 汇总本帧所有水面，`MouthBlend`、`RippleSolve` 和 `CoastAdvance` 可分别定位河口、接触波与海岸计算。计时范围有嵌套，不能相加作为总耗时。

`Automation RunTests DreamWater.` 覆盖水体查询、几何、水流、交互、尾波、光学、海岸和瀑布。定向检查可用编辑器下的 `DreamWater.River.LandscapeLayer`，以及 `DreamWater.River.RockDrift`、`DreamWater.Hydro.DryOptics`、`DreamWater.Wake.History` 和 `DreamWater.Optics.ExitLens.`。地表洪水遮罩请单独执行 `Automation RunTests DreamSurface.Drainage`。`DreamWater.Surface.Materials` 的材质绑定检查需要可渲染的 RHI，使用 `-nullrhi` 时会跳过。反射、镜头穿越水线和分屏效果需要实际观察。参见[测试和工具](tools/tests.md)。
