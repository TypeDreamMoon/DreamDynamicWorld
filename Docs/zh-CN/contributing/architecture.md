---
title: 架构
description: 共享模型、参数集合与源码布局。
---

插件开发笔记：各子系统如何共享其模型与参数，以及代码所在的位置。每个子系统都遵循的约定见[概览](../index.md)；构建与测试见[测试与工具](../tools/tests.md)。

<a id="the-shared-wind-model"></a>

## 共享风模型

* `Shaders/Shared/DreamWindShared.h` 是解析模型的唯一来源。它以 HLSL/C++ 共同子集编写，被计算着色器、Niagara DI 模板、DreamShader `Function` 块（通过 `#include` 提升）**以及**通过 `DreamWindHlslShim.h` 的 C++ 所包含。整数哈希晶格上带解析导数的值噪声；噪声的旋度给出无散度湍流；阵风锋面横跨风向拉伸并向下风向平流。
* 风源从不*叠加*：消费方按风源的影响范围权重向其速度混合，因此风源的效果永远不会超出自身强度累积，结果与帧率无关。在 GPU 上，体积将*总*风向风源混合（残差朝向 `source − analytic`）。
* 体积每帧由更新通道重新基准化（通过上一窗口的半拉格朗日回溯），因此跟随相机不产生拷贝开销；位于旧窗口之外的单元格从零开始。两个层级共用一个着色器：远层级以 4× 体素运行同一通道；消费方在其窗口内取近层级，窗口外取远层级。同一时间只有一个世界驱动共享渲染目标（插件的共享渲染目标规则：见[共享渲染目标](../world/clock.md#shared-render-targets)）。
* 风在共享集合中的部分是十个 float4（`DreamWind_P0..P2`，`V0`/`V1` 近窗口，`V2`/`V3` 远窗口，`T0..T2` 地形风图），其布局与 `DW_UnpackParams` / `DW_UnpackVolume` / `DW_UnpackTerrain` 期望的完全一致；DI 与计算通道使用相同的打包方式。参数 id 由名称派生，因此重新生成的集合会保留它们。
* 共享头文件中的每个函数都带有 `DW_FN` —— 在 C++ 中为 `inline` —— 因为每个包含该头文件的 C++ 文件都会编译整个模型；在逐文件构建（项目的自适应非 unity 构建、测试宿主）时，普通函数会在每个文件中被定义。
* 地形：风图是一个由普通浮点数构成的数据资产（`UDreamWindTerrainMap::Texels`），因此 CPU 采样读取的正是 GPU 所用的那些数值；子系统在活动风图变化时将其上传到 `RT_DreamWindTerrain`（材质引用的固定 2D 渲染目标）。相对于盒式模糊副本的高度 = 暴露度 → 速度倍率；模糊后的坡度经钳制 → 朝更低地面转向。其下方没有任何东西的纹素按已见的最低地面计算，而不是当作坑洞。

<a id="shared-headers"></a>

## 共享头文件

每个由两侧共同求值的模型都是 `Shaders/Shared/` 中的一个头文件，以 HLSL/C++ 共同子集编写，并通过一个小型垫片编译进 C++：

| 头文件 | 模型 |
| :-- | :-- |
| `DreamWindShared.h` | 解析风、风源、地形风图与风影 |
| `DreamWeatherShared.h` | 各区域的衰减以及降水类型的划分 |
| `DreamSurfaceShared.h` | 表面状态、水洼、积雪边缘、玻璃雨痕、积水 |
| `DreamAtmosphereShared.h`, `DreamAtmosphereScattering.h` | 大气的散射及其查找表坐标 |
| `DreamSkyGradeShared.h` | 天空风格的调色 |

<a id="layout"></a>

## 布局

```
DreamDynamicWorld/
  DreamDynamicWorld.uplugin
  Config/DefaultEngine.ini        CoreRedirects for the old /DreamWind mount point and MPC_DreamWind
  Source/
    DreamDynamicWorld/            core: world clock, sun and moon, calendar, shared parameters, scheduler, snapshots,
                                  view probe and rooms, shared render targets, quality levels, configs, console
    DreamSky/                     sky actor, style, lighting, modifiers, sky cloud renderer, night sky, lens effects
    DreamCloud/                   cloud volumes
    DreamAtmosphere/              the atmosphere's tables and aerial perspective
    DreamWeather/                 channels, presets, selectors, modifiers, zones, storms, queries, shelters,
                                  lightning, fall paths, weather map, cloud painting, radar, clock and weather widgets
    DreamWeatherFX/               rain, snow, hail, sleet and dust around the view, fog actors, whirlwinds,
                                  weather status, camera shake
    DreamWeatherAudio/            the weather's sound, thunder, ambiences
    DreamSurface/                 surface state and maps, masks, roof captures, drip lines, footprints, vehicle glass
    DreamWater/                   water bodies, caustics
    DreamWind/                    wind subsystem, settings, sources, global actor, volumes and fluid, terrain maps,
                                  force component, demo actors
    DreamWindNiagara/             UNiagaraDataInterfaceDreamWind
    DreamWorldSequencer/          the Time of Day and Weather tracks
    DreamWorldEditor/             toolbar menu, cloud painting tab, DreamDynamicWorldSetup commandlet, editor tests
    DreamWorldPlayEditor/         Sequencer track editors, DreamWorldPlaySetup commandlet
    DreamWindEditor/              Tools menu, terrain baker, DreamWindSetup commandlet
  Shaders/Shared/                 the models shared by the CPU and the GPU (above)
  Shaders/Private/                the compute and pixel passes and the material includes
  DShader/                        DreamShader sources of the materials and material functions
  DFX/                            DreamFX sources of the Niagara systems and modules
  Content/                        the generated and hand-made assets, one folder per subsystem
  Tools/TestHost/                 the test host template, its generator, the test runner and sky scripts
  Tools/Showcase/                 the showcase tours, contact sheets and the GPU measurements
  Docs/                           these pages; Docs/zh-CN/ their Chinese translation
```
