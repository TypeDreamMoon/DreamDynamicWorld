---
title: 大气
description: 大气的一个物理模型，用于天空、其光照和空气透视。
---

模块 `DreamAtmosphere`。大气的散射来自一个物理模型，`Shaders/Shared/DreamAtmosphereShared.h` 与 `DreamAtmosphereScattering.h`，为 GPU 编译为 HLSL，为 CPU 编译为 C++（`DreamAtmosphereHlslShim.h`）：一颗带大气层的行星，气体产生的瑞利散射（蓝色，8 km 标高），雾霭产生的米氏散射与吸收（白色、前向、1.2 km），吸收的臭氧层（约 25 km 高处：它让暮光中的天顶保持蓝色），地面的反照率，以及把多次散射的光合并到一张表中（Hillaire 2020）。亮度按大气外光照的每单位照度输出，因此太阳和月亮读取相同的表。

大气是 `FDreamAtmosphereParameters`（每兆米系数；默认为地球的），来自 *Project Settings ▸ Dream Atmosphere*，直到天空风格设置自己的（`UDreamAtmosphereSubsystem::SetParameters`）。世界的 `UDreamAtmosphereSubsystem` 据此在 GPU 上构建三张查找表（`UDreamAtmosphereTables`，材质可采样的渲染目标），并且仅在它变化时重建它们：

| 表 | 尺寸 | 包含 |
|---|---|---|
| 透射率 | 256 × 64 | 光到大气顶部的透射率，按高度和天顶角（Bruneton 坐标） |
| 多次散射 | 32 × 32 | 多次散射的光，按高度和光线角度（在地平线附近更密集） |
| 天空 | 64 × 32 × 32 | 从近地面看到的天空，按视线仰角、从光线起算的环绕角度和光线仰角（视线仰角和光线仰角都在地平线附近更密集，光线从地平线下 20 度开始） |

CPU 的积分精确而缓慢（一个天空值约需几毫秒）：它们用于玩法与天空所需的少数值，也用于测试，测试以它们校验 GPU 的表（`DreamAtmosphere.Gpu.TablesMatchCpu`：4 %，暮光中为 8 %，此时地球阴影边缘是从有限分辨率的表中读取的）。

<a id="the-sky-styles-air-and-grade"></a>

## 天空风格的大气与调色

天空风格携带构成它的大气（*Atmosphere*，一个 `FDreamAtmosphereParameters`）以及覆盖其上的外观（*Grade*，`FDreamSkyGrade`）：大气决定天空的颜色如何随太阳变化并铺展到整个天空；调色在此基础上给出风格的外观，对来自大气的每种颜色（穹顶、雾、云层天空、环境光）都相同，由着色器和 CPU 共享的同一个函数完成（`Shaders/Shared/DreamSkyGradeShared.h`，`DSG_Grade`）。新建的调色是恒等。其控制项：

| 控制项 | 作用 |
|---|---|
| *Gradient Blend* | 0（所有内置风格）：物理天空，经过调色。1：*Dome* 组的解析渐变，与旧天空完全一致（光照和穹顶皆然）。介于两者之间：混合，用于在大气效果之上获得手绘外观，或用于比较。 |
| *Match Style Brightness* | 开启（默认）：天空在每个时刻的亮度都与 *Dome* 组的天顶和地平线曲线一致，其颜色及其分布由大气决定，因此风格的曝光、光照和环境光保持原有调校。真实的暮光会衰减数千倍，游戏的曝光不会跟随：关闭时，使用大气自身的亮度（用于物理相机）。 |
| *Light Saturation* | 阳光保留多少大气的颜色：1 为日落时大气的深红色，默认 0.7 为克制的暖光，0 为白色。 |
| *Exposure*、*Saturation*、*Hue Shift*、*Contrast* | 随太阳仰角变化的曲线：更亮或更暗、更浓郁（动漫天空）或更灰、偏向青色或紫色，对比度以中灰为中心。 |
| *Tint*、*Zenith Tint*、*Horizon Tint*、*Tint Spread* | 覆盖整个天空的颜色，以及头顶和地平线处各一种颜色并沿天空向下混合（低于 1 时天顶色调会延伸到较低处），每一项都是随一天变化的曲线。 |
| *Afterglow* | 暮光（太阳位于地平线下 0 到 12 度）的缩放。 |
| *Grade ▸ Weather* | 阴天对饱和度的保留量和对曝光的削减量，尘埃的颜色与强度，以及雾使天空变灰的程度。 |

`DreamSky.Grade` 检查调色（恒等、每个控制项、沿天空向下的色调、天气）。

<a id="the-sky-on-the-air"></a>

## 基于大气的天空

在大气的表构建完成之后（需要渲染器；CPU 保留天空表的副本，每次构建时回读一次），天空便依据这些表绘制和光照（`DreamSky::AtmosphereBridge`，在风格的天气之后）：穹顶显示由太阳和月亮照亮的物理天空（`DSky_SkyBackdrop`，天空云渲染器以相同方式为其云层之间的大气调用：天空表，`DDW_AtmosphereSun` / `DDW_AtmosphereMoon`，调色的 `DDW_SkyGrade0..3`）；风格的太阳光晕、月亮光晕和绘制式余晖属于渐变，并随渐变淡出（大气有自己的辉光和暮光）。太阳光是在大气之外的太阳乘以其透射率（保留天气的变暗），其颜色由 *Light Saturation* 柔化，并由调色染色；环境光、雾的颜色以及穹顶的天顶和地平线（天空光的捕获所观察的值）来自在 CPU 上采样并经过调色的天空；高度雾只保留天气的密度（晴朗大气由空气透视负责）。在天空的颜色中，月亮像真实的月亮那样发光（*Project Settings ▸ Dream Atmosphere ▸ Moon Sky Illuminance*，即其占太阳的比例），因此暮光保留太阳的靛蓝色，而不是被月光照成的蓝色；在大气几乎没有自身光照的地方（太阳远在地平线下、月亮也已落下），风格的夜晚接管。月亮对场景的光照保留风格的曲线。没有这些表时，一切都使用风格的曲线。`DreamSky.Atmosphere.PhysicalSky`（在带渲染器时）检查穿过大气的太阳、匹配的亮度、留给空气透视的雾霭，以及渐变混合为 1 时是否精确给出风格的光照。

<a id="without-shader-model-5-mobile"></a>

## 没有 Shader Model 5 时（移动端）

在 GPU 无法构建这些表的地方，天空来自为风格的大气预先烘焙的天空表（风格的 *Atmosphere ▸ Baked Sky*：一张半浮点格式的体纹理 `<style>_SkyTable`，其值乘以 10^4，以便暮光保留其有效位数；对于 CPU，则是每个光照仰角对应的天顶和整圈地平线）。Setup 在带渲染器运行时烘焙默认风格的天空表（`-run=DreamDynamicWorldSetup -AllowCommandletRendering`，不带 `-nullrhi`）；编辑器中的 `DreamSky.BakeSky [style path]` 可烘焙任意风格的。一次烘焙只对制作它时所用的大气有效：更改 *Atmosphere* 后需重新烘焙（在此之前，那里的天空使用渐变）。烘焙数据还记录烘焙时天空表的存法编号（*Baked Sky ▸ Layout*，即每个纹素代表哪个方向，对应 `DreamAtmosphereShared.h` 里的 `DSA_SKY_LAYOUT`）：编号与当前读取天空所用的不同时，该烘焙不会被使用，没有编号的旧烘焙（算作 0）也一样。此时天空使用渐变，日志会警告一次并指出是哪份烘焙，重新烘焙该风格即可。改动天空表的坐标换算时必须增大这个编号（否则 `DreamAtmosphere.Model.SkyTableLayout` 不通过）。那里会关闭空气透视（它需要 GPU 的表）。`r.DreamAtmosphere.ForceBakedSky 1` 在桌面 GPU 上采用烘焙的天空，以便比较；`DreamSky.Atmosphere.BakedSky` 检查它是否像 GPU 的表那样照亮天空。

<a id="comparing-with-the-old-sky"></a>

## 与旧天空比较

`r.DreamSky.PhysicalSky 0` 仅凭风格的曲线绘制并照亮天空，`r.DreamSky.GradientBlendOverride <0..1>` 设置混合量（低于 0：用风格自身的值），`r.DreamAtmosphere.AerialPerspective 0` 把空气从场景中移除。新旧对比要看的是：正午时天顶更深蓝，地平线更淡更亮；日落时深蓝的天空压在沿地平线的一条橙色带上，而旧版整体是淡紫色；暮光中靛蓝的天空压在红橙色的带上；夜晚、阴天以及每个时刻的亮度都相同（风格的）；沙尘中空气呈赭色；从高处看，远处的陆地随距离变得更蓝更淡，在地平线处与天空相接，而雾天的雾属于天气（高度雾、穹顶的霾和云对雾的复制都取相同的颜色和密度）。当 *Gradient Blend* 为 1 时，画面与旧版逐像素一致（在单帧噪声的范围内）。

<a id="aerial-perspective"></a>

## 空气透视

眼睛与场景之间的空气：每帧在相机前方有一个 froxel 体积（32 × 32 个单元，32 个深度切片直至 64 km，靠近眼睛处更密），其中保存着空气从太阳和月亮散射向眼睛的光以及它让穿过的光，来自同一套模型和查找表（`Shaders/Private/DreamAtmosphereAerial.usf`）；一个全屏通道按深度把它叠加到不透明场景上，在景深之前。远处的陆地变蓝变淡，在地平线处与天空相接；夜晚其中只有月亮微弱的光。天空本身不受影响（远平面，以及 *Sky Distance* 之外的穹顶）：穹顶已经承载了空气，天空云渲染器按深度把自己的霾叠加到它的云上。世界自身的视图扩展绘制它（`FDreamAtmosphereViewExtension`，优先级 10：扩展按从高到低执行，所以它先于天空的扩展在那里添加的每一个通道，其中包括它从云底之上叠加到场景上的云，因此这些云绝不会重复受这份空气影响）。在光照与半透明之间没有扩展钩子，而引擎的雾就在那里（`PrePostProcessPass` 需要渲染器的内部输入，插件无法触及），因此近处的半透明会取用其后方物体所受的空气：那么近，量很小。日后要做到精确的途径是：为半透明材质提供一个材质函数，在像素自身的深度读取该体积，并由合成把那些像素让给它。*Project Settings ▸ Dream Atmosphere ▸ Aerial Perspective*：开或关、距离多远、*Distance Scale*（大于 1 时，游戏中几公里的距离读作景观中的几十公里）、海平面、体积的单元数和步数；`r.DreamAtmosphere.AerialPerspective 0` 可将其关闭以作对比。**高度雾属于天气**：空气本身属于空气透视，因此天空的基础霾若放进高度雾就会重复计算（天空风格在接管大气时会交出它的霾）。在天空风格驱动它们之前它使用的光照：*Lights*（空气之外太阳和满月的照度，以场景单位计；时钟的太阳和月亮给出方向，月相使其变暗）。**它跟随天气**（`FDreamAtmosphereWeather`，由天空每帧设置）：在云层之下，空气由云层而非太阳照亮——太阳和月亮的那份光按风格的 *Overcast Light Dimming*（以及沙尘的 *Dust Sun Dimming*）调暗，其余部分以均匀的灰色补回，亮度与晴空的地平线相同（暴风雨下更暗，*Storm Darkening*），并且调色所用的天气（*Overcast Saturation*、*Overcast Exposure*、*Fog Grey*、沙尘的色调）像作用于天空一样作用于它，因此阴天下的山丘变得灰暗，而不是晴日的蓝色。晴好天气让空气保持原样；`r.DreamAtmosphere.AerialWeather 0` 无论天气如何都保持清澈的空气，以便对比。`DreamAtmosphere.Gpu.AerialMatchesCpu` 把体积固定为 CPU 沿每个单元射线的步进结果；`DreamSky.Atmosphere.AerialWeather` 固定天空传给它的天气。
