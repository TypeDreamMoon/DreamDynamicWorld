---
title: 设置
description: 启用插件，运行 Setup 命令行工具并放置 Actor。
---

<a id="requirements"></a>

## 要求

- Unreal Engine 5.8。
- 引擎的 **Niagara** 和 **MetaSound** 插件（插件会启用它们）。
- 天空云渲染器、风流体、表面贴图和大气查找表需要桌面渲染器（Shader Model 5）。在移动端渲染器上，它们各自回退到更廉价的形式；[画质等级](../quality.md) 说明了具体是哪种。

材质和特效以 [DreamShader](https://shader.toolchain.64hz.cn) 源文件（`DShader/`）和 [DreamFX](https://fx.toolchain.64hz.cn) 源文件（`DFX/`）的形式编写。由它们生成的资产已随插件提交，因此只有在需要修改它们时才需要这些插件。

<a id="setting-up-a-project"></a>

## 设置项目

1. 将插件复制到项目的 `Plugins/DreamDynamicWorld` 中，启用并构建。
2. 将插件 `Config/DefaultEngine.ini` 的 `[CoreRedirects]` 复制到项目的 `Config/DefaultEngine.ini` 中。它们保留了指向旧 `/DreamWind` 内容和 `MPC_DreamWind` 加载的引用（在 2026-08-18 之前，风是一个独立插件 DreamWind；其模块名、类名、`DreamWind.*` 控制台变量和参数名均未改变）。包重定向在插件配置合并之前读取，因此仅靠插件中的副本不会生效。
3. 可选：运行 Setup 命令行工具（见下文）。它生成的每个资产都已随插件提交；运行它是为了修复这些资产，或在更改它们的来源之后运行。
4. 在关卡中放置一个 **`ADreamSky`**，并移除关卡自带的方向光、天空光和高度雾：天空拥有并驱动它们。
5. 放置一个 **`ADreamWeather`** 以开启天气（没有它时，天空保持其风格）；如需风，可选放置一个 **`ADreamWindGlobal`**（[设置关卡](../wind/index.md#setting-up-a-level)）。

[展示关卡](../tools/showcase.md) 已放置并连接好所有 Actor；从编辑器的 *Dream World ▸ Demo Maps* 菜单打开它，看看一个关卡是什么样子。

<a id="the-setup-commandlet"></a>

## Setup 命令行工具

```powershell
UnrealEditor-Cmd.exe <project>.uproject -run=DreamDynamicWorldSetup [switches] -unattended
```

不带任何开关时，它会创建（或修复）共享资产：包含各子系统参数的共享参数集合（`MPC_DreamDynamicWorld`）、风的渲染目标和预设、默认天空风格、天气图和预设、表面贴图、云的全景图和 3D 噪声、星图、银河、月球贴图以及天空光的白色立方体贴图。

| 开关 | 作用 |
| :-- | :-- |
| `-TestMap` | 还会写出天空测试关卡 `Lvl_DreamSkyTest`（配合 `-Force` 覆盖已有文件） |
| `-CloudTestMap` | 还会写出云体积测试关卡 `Lvl_DreamCloudVolumeTest`（配合 `-Force` 覆盖已有文件） |
| `-SurfaceTestMap` | 写出表面测试关卡 `Lvl_DreamSurfaceTest` |
| `-PlantMeshes` | 重新生成五种[植物模型](../surfaces/plants.md)和 `MI_DreamPlantLow`。从源码重建时，先运行一次基础生成以备好渲染目标与参数集，再依次编译 `MF_DreamPlantMotion` 和 `M_DreamPlant`，最后带上此开关运行。 |
| `-WindFieldTestMap` | 写出风场测试关卡 `Lvl_DreamWindFieldTest` |
| `-WorldShowcase` | 写出展示关卡、其黄昏关卡及它们的资产（每次运行都重新生成） |
| `-ForceStyle` / `-ForcePresets` | 将类默认值写入现有的默认天空风格 / 天气预设之上 |
| `-ForceCloudNoise` | 重新生成云的 3D 噪声 |
| `-StarCatalogue=<path>`, `-ForceStarMap` | 指定星表的读取位置（默认 `<project>/Saved/StarData/bsc5.dat.gz`），并重新构建星图（[星空](../sky/night.md#stars)） |
| `-ForceMilkyWay`, `-MilkyWayPreview` | 重新烘焙银河；预览还会写出 `Saved/DreamDynamicWorld/MilkyWay.bmp` |
| `-MoonMap=<path>`, `-ForceMoonMap` | 指定 NASA 月球图像的读取位置（默认 `<project>/Saved/MoonSource/lroc_color_2k.jpg`），并重新烘焙月球贴图（[月球表面](../sky/night.md#the-moons-face)） |
| `-AllowCommandletRendering` | 不加 `-nullrhi` 时：还会为移动端烘焙默认风格的天空查找表（[大气](../atmosphere.md#without-shader-model-5-mobile)） |

另外还有两个命令行工具用于设置插件的某一部分：

- `-run=DreamWorldPlaySetup -ShowcaseMap` 写出玩法展示关卡和音频资产（声音图表、森林环境预设和两个声音类）；`-ForceAudio` 重新构建图表，`-Force` 重新构建关卡。请在 `DreamDynamicWorldSetup` 之后运行它。
- `-run=DreamWindSetup` 只创建或修复风的资产，如同 *Tools ▸ DreamWind: Setup Assets* 所做的那样。

<a id="where-to-go-next"></a>

## 下一步

- [世界时钟](../world/clock.md)：一天中的时间、太阳和月亮，以及其他所有子系统所依赖的基础。
- [天空](../sky/index.md) 和 [天气](../weather/index.md)：每个关卡都会放置的这两个 Actor。
- [表面](../surfaces/index.md)、[水](../water.md) 和 [风](../wind/index.md)：天气对世界所做的影响。
- [控制台命令](../tools/console.md) 和用于试验的[编辑器工具](../tools/editor.md)。
