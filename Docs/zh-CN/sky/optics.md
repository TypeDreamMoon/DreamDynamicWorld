---
title: 光照与光学
description: 光束、镜头光晕、镜头上的雨滴与冰霜、热浪、彩虹与晕。
---

<a id="light-shafts"></a>

## 光束

在碎云之下，天空云渲染器绘制云层下方空气向视角散射的阳光，且仅在其阴影放行之处：光束从云隙间落下，无论太阳在视野中还是在它背后都能看到。视角的每条光线都在云底之下的大气中步进，每一步都沿太阳方向读取云层自身在地面上的阴影（即太阳光函数所读取的纹理），因此光束出现在地面阴影所在之处。风格的 `LightShafts` 设定其绘制亮度（`Intensity`）、所显现于的霾（地面处每 km 的 `Density`，`ScaleHeight`，向太阳散射的程度，`Anisotropy`）、沿视线延伸的距离（`Distance`）以及天气的霾使其增厚的程度（`WeatherHaze`）；它们随着云量散开而出现（`CoverStart` 到 `CoverFull`：晴空不投射任何光束），并随太阳落到地平线以下而消失。天空修饰器的 *Light Shafts* 会对其进行缩放。步进每帧取相同的采样（`DreamSky.LightShafts.Samples`，24），不会跨帧累积：电影帧或切换镜头时显示的就是它们当时的样子。`DreamSky.LightShafts` 对其进行乘算（0 表示不显示）；`DreamSky.LightShafts.Debug 1` 以灰度显示每条光线沿途的空气获得多少阳光。在 1080p 下约耗时 0.04 ms，晴空或太阳落下时不产生开销。

<a id="lens-flare"></a>

## 镜头光晕

当太阳在视野中时，天空会在景深之后将镜头光晕绘制在场景之上，采用风格的 `LensFlare.Preset` 之一：*Natural*（一团柔和的光晕、一个淡淡的圆环，以及沿从太阳穿过视野中心的连线分布的几种颜色的鬼影）、*Anamorphic*（横贯太阳的一条长长的蓝色光条）或 *Stylized*（扁平的六边形和清晰的圆环，适合卡通与手绘风格）；*None* 为默认，不绘制任何内容——镜头光晕是项目自行选择开启的效果。其亮度等于屏幕上太阳的显示亮度除以 `LensFlare.Threshold`（1 = 白色），再乘以 `Intensity`，颜色为太阳自身的颜色乘以 `Tint`：亮度是从画面本身在太阳圆面上测得的，因此飘过太阳的云、挡在它前面的墙或日食都会削弱它或使其消失，并且随着太阳离开视野而淡出。不会跨帧累积。天空修饰器的 *Lens Flare* 会对其进行缩放；`DreamSky.LensFlare` 对其进行乘算（0 = 无），`DreamSky.LensFlare.Preset` 强制指定预设。在 1080p 下约耗时 0.03 ms，与云由什么绘制无关。

<a id="rain-on-the-lens"></a>

## 镜头上的雨滴

启用风格的 `ScreenDroplets.bEnabled`（默认关闭：镜头效果由项目自行选择）后，雨滴会落在相机镜头上，叠加在完成后的画面上，位于上采样之后：两种大小的水珠，每一颗都像小透镜一样折射其背后的画面，存在一段时间后干去，当整个屏幕湿透后还会有水滴流下。当视角身处雨中（不是雪中）并迎着雨时，镜头会变湿——向上看比向下看沾得更多，有风时更多——并在屋檐下、室内（视角探测）或雨停之后，历经 `WetSeconds` 和 `DrySeconds` 干去；电影帧或时钟跳转时会显示届时应有的状态。湿润程度 `UDreamSkySubsystem::GetScreenWetness` 无论是否绘制水滴都会保留，供游戏自行使用。风格设定其数量（`Intensity`）、大小（`DropSize`）以及折射画面的程度（`Refraction`）；`DreamSky.ScreenDroplets <intensity>` 无论风格如何设定都会绘制它们（-1 = 采用风格的值）。在 1080p 下镜头湿润时约耗时 0.05 ms，干燥时不产生开销。

<a id="frost-on-the-lens"></a>

## 镜头上的冰霜

启用风格的 `ScreenFrost.bEnabled`（与水滴一样默认关闭）后，冰霜会在同一通道中于镜头上生长：从边缘向内蔓延，先出现在四角，其前沿以晶体羽化，背后是一片磨砂玻璃，使画面模糊并泛白，其晶面的棱边与颗粒会捕捉光线。当视角身处寒冷中的雪里时它会生长——从 `StartsBelow`（0 C）到在 `FullBelow`（-8 C）时达到的最大程度，有风时更多——历时 `FreezeSeconds`；雪停之后身处寒冷中它会保持，历经 `LingerSeconds` 淡去；在室内（视角探测）或温暖处，它会历经 `MeltSeconds` 融化，若绘制水滴则化为镜头上的水滴。电影帧或时钟跳转时会显示届时应有的状态。结霜程度 `UDreamSkySubsystem::GetScreenFrost` 无论是否绘制都会保留。风格设定其厚度（`Intensity`）、晶体的大小（`CrystalSize`）、使画面模糊（`Blur`）与折射（`Refraction`）的程度，以及其 `Tint`；`DreamSky.ScreenFrost <intensity>` 无论风格如何设定都会绘制它（-1 = 采用风格的值）。在 1080p 下冰霜较厚时约耗时 0.2 ms，镜头清晰时不产生开销。

<a id="heat-haze"></a>

## 热浪

在炎热的日子里，地平线附近远处的景物会摇曳、升腾——不是发生在镜头上，而是在空气中，因此风格的 `HeatHaze` 默认开启。它在同一通道中依据场景深度绘制：在地平线 `BandDegrees`（2.5）度以内，从 `NearDistance`（50 m）开始，到 `FullDistance`（400 m）时达到最强，并锁定于世界方向，因此视角转动时它固定在其所在之处。强度 `UDreamSkySubsystem::GetHeatHaze` 随气温从 `StartsAbove`（24 C）到 `FullAbove`（36 C）达到最强，还取决于太阳高度、晴空与干燥空气；风会将其吹散。`Intensity` 设定其偏移画面的幅度（1 = 在 1080p 下约 2.5 像素），`Speed` 设定其闪烁的速度；`DreamSky.HeatHaze <intensity>` 无论风格如何设定都会绘制它（-1 = 采用风格的值）。

<a id="rainbow"></a>

## 彩虹

在同一通道中，远处的雨会绕着正背对主光源的点显现彩虹：第一道虹内侧 40.6 度为紫色、外侧 42.3 度为红色，其内侧有一圈辉光，较淡的第二道虹（`SecondBow`，0.43）位于 50.4 到 53.5 度之间，颜色次序相反，两者之间的天空更暗。当空气中有雨时它会出现——下雨期间以及雨停后的 `LingerSeconds`（90）内——条件是光源低于 42 度且不被云遮挡（全阴天会将其遮住），雨的距离从 `NearDistance`（20 m）到 `FullDistance`（250 m）时达到完全：因此多见于清晨或傍晚低太阳下阵雨转晴之时，以及明亮月亮旁的淡淡月虹。它是空气自身的光，因此风格的 `Rainbow` 默认开启；`Intensity` 设定亮度，`Width` 设定其色彩的展开范围，`Patchiness` 设定其破碎程度。其显现的强度为 `UDreamSkySubsystem::GetRainbow`；`DreamSky.Rainbow <intensity>` 无论风格如何设定都会绘制它（-1 = 采用风格的值）。

<a id="the-sun-and-the-moon-larger-near-the-horizon"></a>

## 太阳与月亮在地平线附近更大

圆盘越接近地平线时被画得越大 —— 这就是被画出来的月亮错觉：风格的 `SunDiskScale` 和 `MoonDiskScale` 是随各自高度变化的曲线，再乘以 `SunDiskSize` / `MoonDiskSize`（默认在地平线处再大半倍，从约 20 度往上则保持不变），在任何纬度和季节都相同。只有看到的圆盘会变大：它的辉光也随之变大（其指数除以缩放比例的平方），日食的日冕、月食投在月亮上的阴影、月亮的华以及镜头光晕也是如此；光源的源角度，以及由此决定的阴影柔和度，保持不变。天空修饰器的 *Disk Scale* 会把两者都转向它自己的值。

<a id="halos-and-the-corona"></a>

## 晕与华

在高空冰云的一片云层之下，穹顶围着主光源（太阳，或夜间的月亮）画出 22 度晕，其锐利的内边缘为红色，向外渐变为白色（`Radius`、`Width`），以及它两侧、位于光源高度上的幻日，朝向光源的一侧为红色，向外拖着白色的尾巴；随着光源升高，它们向外移动（地平线处 22 度，升高 30 度时为 29 度），超过约 55 度后消失；云层还会让它们周围的天空略微泛白（`Milkiness`）。在更薄的云中，月亮有华，其蓝白色的光辉外圈是棕红和蓝色，这是水滴的衍射（`CoronaRadius`，第一个红环，2.5 度；若画出的月亮半径更大，则为该半径的 2.5 倍）。它们存在于照亮高空云的光中，在云的薄纱里最亮，无论从哪个视角看都一样。风格的 `Halos` 决定它们在高空云量多少时出现（晕为 `HighCoverFrom` 0.45 到 `HighCoverFull` 0.8，华为 `CoronaCoverFrom` 0.4 到 `CoronaCoverFull` 0.7：风格自带的薄卷云为 0.35，两者都不显示）以及有多亮（`Intensity`、`SunDogs`、`Corona`）；天空修饰器的 *High Cloud Cover* 会带来一片云层（展示关卡的晴朗早晨在 8 点到 9 点之间就有这样一片）。逐渐合拢的阴天会把它们遮住。
