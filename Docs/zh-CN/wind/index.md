---
title: 风
description: 风的各个层与设置，以及在材质、Niagara 和玩法中读取风。
---

模块 `DreamWind`、`DreamWindNiagara` 和 `DreamWindEditor`。一个动态的、世界尺度的风场，构建目标是**在关键处开销低，且处处一致**：一个在 CPU 和 GPU 上以相同方式求值的解析模型，外加用于局部空气的小型跟随相机体积。[地形风图与流体](terrain-and-fluid.md)、[旋风](whirlwinds.md)、[调试视图](debugging.md) 和 [性能](performance.md) 各有自己的页面。

| 层 | 内容 | 开销 | 读取者 |
| :-- | :-- | :-- | :-- |
| **L0 解析** | 方向 · 速度 · 移动阵风锋 · 旋度湍流，是（位置、时间）的纯函数 | 仅 ALU，3 次（廉价）或 6 次（完整）噪声求值；CPU 上 0.05 µs / 0.09 µs | 所有读取者 |
| **L1 地形** | 覆盖关卡的一张烘焙 2D 地图：山脊处风更强，凹地受到遮蔽，风会转向山谷，且关卡几何体会投下**风影**（墙体、岩石、山丘顶部；实体内部无风） | 1 次双线性采样 + 阴影步进的 25 次，每张 256² 地图约 1 MB（带最大高度链时为 2 MB） | 所有读取者 |
| **L2 体积** | 两个跟随相机的 64×64×32 RGBA16F 窗口（近处：1 m 体素 / 64 m，远处：4 m 体素 / 256 m）；流体绕过墙体（绕过建筑流动、拐角涡流、背风处回流）、源的脉冲和尾流；或者在关闭流体时，对残余风进行平流和衰减 | 两个网格共 0.2 ms（流体），约 8 MB | 材质（默认开启）、Niagara GPU |
| **L3 源** | 具有作用范围的速度场：定向 / 径向 / 涡旋球体（定向和涡旋可沿其轴**拉伸**成喷流），以及**遮蔽**盒（内部无风区域、风区）；跟随 Actor 的瞬态脉冲或组件 | 每个源，最多上传 64 个 | CPU 采样、体积、Niagara |

所有使用方都由同一个 `UDreamWindSubsystem` 提供数据：

* **材质** — 共享的 `MPC_DreamDynamicWorld` + `MF_DreamWindSample`（DreamShaderLang，`DreamSource/Shader/`）
* **Niagara** — 在 CPU VM 和 GPU 上使用 `UNiagaraDataInterfaceDreamWind`（`SampleWind`、`GetGlobalWind`），以及 `DreamWindForce` 模块（DreamFXLang，`DreamSource/FX/`）
* **C++ / 蓝图** — `UDreamWindSubsystem::SampleWind`，无 GPU 回读
* **所有读取引擎 `WindDirectionalSource` 的系统** — SpeedTree、Chaos Cloth、AnimDynamics、Groom、Niagara *Wind Force* — 都通过一个受驱动的引擎风组件

<a id="setting-up-a-level"></a>

## 设置关卡

整个插件共用的[设置](../getting-started/setup.md)会创建风所需的资产。**Tools ▸ DreamWind: Setup Assets**（或 `-run=DreamWindSetup`）只创建或修复风相关部分：共享集合、位于 *Project Settings ▸ DreamPlugin ▸ Dream Wind* 中路径下的体积和地形渲染目标，以及风预设 `/DreamDynamicWorld/Wind/Presets/DWP_Calm | DWP_Breeze | DWP_Storm`。所有这些都已随插件提交。

1. 可选：在关卡中放置一个 **`ADreamWindGlobal`** Actor，以编辑全局风（方向、速度、阵风、湍流）。没有它时，应用项目默认设置。
2. 其 **Bake Terrain Map** 按钮会把关卡的碰撞追踪成一张 `UDreamWindTerrainMap`（`<Level>_WindTerrain` 位于地图旁边），并分配和应用它。烘焙边界默认取关卡的静态几何体；烘焙设置（分辨率、模糊半径 = “山脊”的大小、暴露增益、转向增益、最大转向、纹素扫描）位于该 Actor 上。每个纹素列都会用一个纹素大小的盒体进行扫描，因此比纹素还薄的墙和柱子仍会被检测到——请选择一种分辨率，使需要风影的地方达到约 0.5–1 m 纹素（200 m 上 512 = 39 cm）。带有 **`UDreamWindPassThroughComponent`**（或 Actor 标签 `DreamWind.PassThrough`）的 Actor 会被排除：栅栏、植被、细小道具，以及任何碰撞不应阻挡风的物体。更改它们后请重新烘焙。
3. 移除手动放置的 `WindDirectionalSource` Actor——DreamWind 会为你驱动一个。

<a id="materials"></a>

## 材质

调用 `MF_DreamWindSample(WorldPosition)` → `Velocity`（cm/s）、`Gust`、`Speed`、`Direction`。在 World Position Offset 中用 `Velocity * (Response * TipMask)` 弯曲几何体。两个静态开关，在每个材质实例上暴露：

* **Wind Volume**（开启）— 在其窗口内加入动态体积：最多两次纹理采样。正是它让草对脉冲和尾流作出响应；在最廉价的植被上将其关闭。
* **Wind High Quality**（关闭）— 用 2 个阵风八度 + 2 个旋度八度 + 垂直湍流，替代 3 次求值的低成本风。适用于主角级植被、类布料薄片。

这些开关会以字面常量形式传入 HLSL，因此着色器编译器会折叠掉该分支。参见 `DreamSource/Shader/Materials/M_DreamWindGrass.dsm` 和 `M_DreamWindDebug.dsm`（把方向绘制为色相、速度绘制为亮度——把它放在一个大平面上）。

<a id="niagara"></a>

## Niagara

添加一个 `Dream Wind` 数据接口（User 参数），并在 Particle Update 中于 *Solve Forces and Velocity* 之前使用 `DreamWindForce(Wind, Drag, Strength, Lift)`；或在你自己的模块中调用 `Wind.SampleWind(Particles.Position, Velocity, Gust)`。`NS_DreamWindLeaves`（GPU）和 `NS_DreamWindDebug`（CPU 箭头网格）是参考示例。
* **从 C++ 设置系统的参数**（`UNiagaraComponent::SetVariableFloat`、`SetVariableLinearColor`、……）：名称必须是完整名称，连 `User.` 也要带上（`TEXT("User.Intensity")`）；没有它时，该调用找不到任何内容，并会被静默忽略。
* **粒子材质通过 *Particle Color* 读取粒子的颜色**（DreamShader 中的 `UE.ParticleColor()`），而不是 *Vertex Color*：在 Niagara 精灵上，顶点颜色完全不携带它（它读出来是白色且不透明），因此系统中写入的色调和 alpha 淡出将永远不会显示。这里的每个天气和风粒子材质都这样做。

<a id="gameplay"></a>

## 玩法

```cpp
UDreamWindSubsystem* Wind = UDreamWindSubsystem::Get(this);
FDreamWindSampleResult W = Wind->SampleWind(Location);          // analytic + live sources, CPU only
Wind->AddRadialImpulse(Explosion, 800.f, 3000.f, 0.3f);          // shockwave
Wind->SetGlobalWindDirectionAndSpeed(FVector(0,1,0), 900.f, 2.f); // blend over 2 s
```
在 Actor 上使用 `UDreamWindSourceComponent` 可提供一个持久的移动源（风扇、尾流、涡旋）。

<a id="how-far-a-fan-blows"></a>

## 风扇能吹多远

源会按作用范围权重将风向自身速度*混合*——它们从不叠加——因此 `Strength` 是作用范围*内部*的速度，只有 `Radius` 和 `Stretch` 决定影响范围。调高 Strength 会让边缘更硬，而不会更远。对于喷流，请设置 **Stretch**：球体会变成一个蛋形，沿 +Direction 在中心前方达到 `Radius × Stretch`（并在后方延伸一个半径）；在 7 m 半径上使用 `Stretch 5` 就是 35 m 的风扇通道。涡旋会以同样方式拉伸成柱状；径向源会忽略它。

<a id="weather-states"></a>

## 天气状态

`UDreamWindPreset` 是保存一份全局风的数据资产；插件附带 `DWP_Calm`（150 cm/s）、`DWP_Breeze`（600）和 `DWP_Storm`（2200）。`Wind->ApplyPreset(Preset, 3.f)` 会向它混合，`ApplyPresetKeepDirection` 会在不改变风向的情况下改变强度，而 `ADreamWindGlobal` 可以固定到一个预设（*Preset*，此时会替换其内联的 *Wind*）。

<a id="interiors-and-wind-zones"></a>

## 室内与风区

地形烘焙是垂直向下的，因此无法知道房子是中空的。请改为放置一个 **Shelter** 类型的源：一个有朝向的盒体（`BoxExtent` 在组件坐标系中，旋转和缩放取自变换），盒内的风变为 `Direction * Strength` —— `Strength 0` 是平静空气（房间、洞穴、墙的背风面），`Strength > 0` 是沿 +X 吹的风区（走廊穿堂风、风洞）。与其他源一样，每个消费者都能看到 Shelter：CPU 采样和 Niagara DI 直接应用它们，材质通过动态体积获取（`InjectRate` 为 60 时几帧内即可稳定）。达到源数量上限时，Shelter 会优先于其他所有源被保留。`ADreamWindSourceActor` 会绘制该盒体。

<a id="wind-pushes-things"></a>

## 风推动物体

`UDreamWindForceComponent`（模块 `DreamWind`）为图元模拟物理的 Actor 上的每个刚体施加来自风场的空气动力阻力（½ ρ C<sub>d</sub> A |v| v，A 取自迎风的包围盒，并扣除刚体自身速度），`ForceScale`、`MaxForce`，并且在启用 `bTestBlocking` 时沿上风向做一次追踪，以检测风场未知的墙壁。

<a id="camera-shake"></a>

## 相机抖动

`UDreamWindCameraModifier`（模块 `DreamWeatherFX`）：从相机处的 `Threshold` 风速到 `FullSpeed`，视野会颠簸（俯仰、偏航、翻滚），随阵风一阵阵出现，在室内由视角探测平息。*Dream Weather Effects ▸ Wind Camera Shake* 会将其添加到每个本地玩家；`Enable(PlayerController)` 则手动完成。
