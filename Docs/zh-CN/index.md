---
title: 概览
description: 适用于 Unreal Engine 5.8 的世界时钟、天空、天气、表面、水、声音、大气和风，在 CPU 和 GPU 上共享同一套模型。
---

DreamDynamicWorld 是一组让世界充满生机的系统，适用于 Unreal Engine 5.8：一个包含太阳和月亮的世界时钟、一片天空、随时间和地点变化的天气、天气在地面上留下的痕迹、随降雨上涨的水、它们的声音、空气的散射以及风。

它们共享一套约定：

- **同一套模型，在 CPU 和 GPU 上以完全相同的方式求值。** 每个子系统的模型都是一个单独的头文件，同时编译为 HLSL 和 C++，因此玩法、布料、材质和 Niagara 之间从不会出现不一致，也不会从 GPU 回读任何数据：玩法查询得到的风，就是草被吹弯时所处的风；脚步检测到的湿润度，就是材质绘制出的湿润度。
- **世界时间的纯函数。** 时间表、风暴、表面状态和云的形状都遵循世界时钟与种子，因此在每台机器上、加载后以及回放中，同一时刻看起来都相同。
- **跟随相机的小型体积和贴图**，用于必须在本地模拟的内容：绕墙的风流体、表面贴图、天气图和脚印。
- **一个材质参数集合**，`MPC_DreamDynamicWorld`，每个子系统都会写入它。一个材质最多只能引用两个集合，因此同时读取风和天空的材质仍会为项目留下一个集合。

<a id="subsystems"></a>

## 子系统

| 子系统 | 模块 | 内容 | 页面 |
| :-- | :-- | :-- | :-- |
| 世界时钟、太阳与月亮、共享参数 | `DreamDynamicWorld`, `DreamWorldEditor` | `/DreamDynamicWorld/MPC_DreamDynamicWorld` | [世界时钟](world/clock.md)，[室内](world/interiors.md) |
| 天空 | `DreamSky` | `/DreamDynamicWorld/Sky/**` | [天空](sky/index.md)，[云](sky/clouds.md)，[夜空](sky/night.md)，[光学](sky/optics.md)，[修饰器](sky/modifiers.md)，[天空时刻](sky/moments.md) |
| 云体积 | `DreamCloud` | `/DreamDynamicWorld/Cloud/**` | [云体积](sky/cloud-volumes.md) |
| 大气 | `DreamAtmosphere` | — | [大气](atmosphere.md) |
| 天气 | `DreamWeather`, `DreamWeatherFX` | `/DreamDynamicWorld/Weather/**` | [天气](weather/index.md)，[雾](weather/fog.md)，[降水](weather/precipitation.md)，[风暴](weather/storms.md)，[气候](weather/climate.md)，[雷达](weather/radar.md) |
| 声音 | `DreamWeatherAudio` | `/DreamDynamicWorld/Audio/**` | [声音](sound.md) |
| 表面 | `DreamSurface` | `/DreamDynamicWorld/Surface/**` | [表面](surfaces/index.md)，[材质](surfaces/materials.md)，[遮罩与脚印](surfaces/interaction.md)，[交互植物](surfaces/plants.md) |
| 水 | `DreamWater` | `/DreamDynamicWorld/Water/**` | [水](water.md) |
| 风 | `DreamWind`, `DreamWindNiagara`, `DreamWindEditor` | `/DreamDynamicWorld/Wind/**` | [风](wind/index.md)，[地形与流体](wind/terrain-and-fluid.md)，[旋风](wind/whirlwinds.md) |
| Sequencer 与玩法展示关卡 | `DreamWorldSequencer`, `DreamWorldPlayEditor` | `/DreamDynamicWorld/Play/**`, `/DreamDynamicWorld/Showcase/**` | [Sequencer](sequencer.md)，[展示关卡](tools/showcase.md) |
| 供其他插件和项目使用 | `DreamDynamicWorldInterface` | — | [接口](world/interface.md) |

每个子系统都保留自己的模块、内容文件夹、设置分区（*Project Settings ▸ DreamPlugin*）和控制台前缀。它们共享核心模块：世界时钟及其调度器与快照，以及共享参数集合。[质量级别](quality.md) 说明了每个子系统如何遵循引擎的可扩展性。

<a id="where-to-start"></a>

## 从哪里开始

- [设置](getting-started/setup.md)：启用插件，运行 Setup 命令行工具并放置 Actor。
- [展示关卡和测试关卡](tools/showcase.md)：一个关卡中展示插件能做的所有事情。
- [编辑器工具](tools/editor.md)和[控制台命令](tools/console.md)：尝试某个一天中的时间、某种天气或某个调试视图。
- [测试与工具](tools/tests.md)和[架构](contributing/architecture.md)，供开发插件时使用。
