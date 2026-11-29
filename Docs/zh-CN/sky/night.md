---
title: 夜空
description: 极光、恒星、月亮、银河、日食与月食、流星和夜光云。
---

<a id="aurora"></a>

## 极光

穹顶将极光绘制成极光椭圆带朝向磁极（北半球朝北，赤道以南朝南）上方的一层层柔光帷幕，从约 95 km 高处一道清晰而更亮的下边缘开始，到 320 km 处逐渐消散，低处为绿色，向上转为紫色。帷幕所在的位置被绘制成细长的带状物，它们游移、折叠并缓慢改变形状（同一平滑噪声场的两份拷贝彼此漂移，在两者几乎重合处被点亮），沿椭圆带拉伸，并在宽广的活动场出现处最强；每条视线射线都以十四个高度穿过这层壳，因此一条带状物就变成矗立其上的一层帷幕，并带有比其余部分伸展得更高的射线所形成的条纹。在卡通云和手绘云之下，它同样保留这种柔光；`Aurora.bStylizedTones`（默认关闭）则在那里把它分成三个干净的色调，位于 `ToneStep1..3`，配合 `ToneSoftness` 和 `ToneLevel1..2`（`DDW_AuroraTones`）。它的 *Shape* 设置（`DDW_AuroraShape`、`2`、`3`）决定带状物的长度、宽度和锐度，射线的间距和对比度，帷幕向上消散的速度、其下边缘和顶部、边缘带的亮度以及椭圆带的宽度。云位于它的前方，它还会稍稍照亮天光。天空变暗后（从民用暮光结束时起）它便会显现，在写实天体模式中出现的程度取决于世界的纬度（`Aurora.StartLatitude` 至 `FullLatitude`，默认 50 至 66 度），在艺术模式中则按风格的 `Aurora.ArtisticPresence` 所述。风格的 *Aurora* 还设置其亮度、颜色、速度，以及弧带向磁极延伸的距离和宽度。天空修饰器的 *Aurora* 可以把它带到任何地方（或将其抑制）；`DreamSky.Modifier.Add Aurora` 可试用它。显示时它在 1080p 下消耗基础通道约 0.16 ms，不显示时不消耗。

<a id="night-glow-and-light-pollution"></a>

## 夜辉与光污染

从日落起，夜空便有自身的微弱辉光（风格的 `NightGlow.Airglow`，低处稍强），城市灯光从地平线升起（`NightGlow.LightPollution`，0 = 荒野；其颜色，以及 `Climb`，即它到达的高度）。天气雾霭将它扩散得更高、更亮，天空云渲染器用它照亮云底（`CloudUnderLight`）：城市上空的阴天会从下方透出暖光。天空修饰器的 *Light Pollution* 为某个地点设置它（例如由覆盖城镇的体积所持有的修饰器），其 *Airglow* 缩放该辉光；`DreamSky.Modifier.Add City` 可试用它。

<a id="eclipses"></a>

## 日食与月食

在写实天体模式下，天空在太阳和月亮排成一线处出现食（`Eclipse.bFromSunAndMoon`；数学见 `DreamSkyEclipse.h`）。在日食中，穹顶按二者的真实位置把月面绘制在日面之上（缩放至所绘制的圆面），太阳的光随其圆面被遮挡的比例而减弱。天空、其光照和曝光保持不变，正如眼睛会补偿减弱的光线，直到圆面大部分消失（`Eclipse.DarkensFrom`，80 %）；接近全食时它们转为深蓝色的暮光，即风格自身的暮光，此时太阳位于地平线下 `Eclipse.TotalityTwilight` 处，而四周地平线泛着橙色（`Eclipse.TotalityRing`：月球阴影之外的远处空气，仍在阳光下），只有最亮的恒星显现（`Eclipse.TotalityStars`），日冕出现，长短不一的冕流延伸达两到三个太阳半径（`Eclipse.Corona`）。在月食中，地球的本影按真实位置扫过月球，把它变成暗铜色，月光减弱到自身的 `Eclipse.BloodMoonLight`。天空修饰器的 *Solar Eclipse* 或 *Lunar Eclipse* 可在任意模式下按食分设定（`DreamSky.Modifier.Add Eclipse`、`BloodMoon`）。没有食时，什么也不绘制，也不产生开销。

<a id="stars"></a>

## 恒星

风格的 `StarField` 决定穹顶的恒星。默认的 *Catalogue* 是真实星空的：耶鲁亮星星表第 5 修订版（Hoffleit & Warren, 1991）中约 9100 颗星，直到 6.5 等，每颗按其相对时钟纬度与本地恒星时的位置安放（共享参数的 `DDW_StarPole`，即世界中的北天极，以及 `DDW_StarEquinox`，即三月春分点），每颗的亮度与其星等相符——`StarContrast` 设置每个星等被绘制得亮多少（1 = 2.512 倍，与天空中相同；默认 0.8 可让暗星留在视野中）——并按 B-V 指数呈现各自的颜色；风格的恒星强度曲线和 `StarTwinkle` 照旧生效（`StarTwinkleSpeed`、`StarSize`，对于风格化散布还有 `StarDimmest`，`DDW_StarLook`），而日全食时仍然只留下最亮的那些。*Stylized* 是穹顶此前绘制的 `StarDensity` 的恒星散布（`DreamSky.StarField 0|1` 可任选其一，或按风格所述）。恒星从一张小贴图读取，`T_DreamStarMap`（球面八面体贴图上的 512 x 512 个格子，最亮的星最靠近每个格子中心），Setup 从星表文件构建它：`-StarCatalogue=<path>`，默认 `<project>/Saved/StarData/bsc5.dat.gz`（星表分发时的 gzip 压缩文件，例如来自 Harvard-Smithsonian Center for Astrophysics 的 Telescope Data Center，或 CDS 的 V/50）；若没有文件，Setup 保持贴图原样，而一个读不出星表的文件（远离其 9110 条记录，或位置与星等超出范围）属于错误，同样保持其原样。星表文件本身不属于插件；贴图才是。

<a id="the-moons-face"></a>

## 月面

月面使用 NASA 的月球彩色图绘制：`lroc_color_2k.jpg`，来自 NASA 科学可视化工作室的 CGI Moon Kit（https://svs.gsfc.nasa.gov/4720；致谢：NASA's Scientific Visualization Studio），它由月球勘测轨道飞行器的 LROC WAC 彩色镶嵌图（亚利桑那州立大学）制作。圆面上的每个点取其月面经度和纬度——近地面朝向地球，月球北极朝向天极（无天平动），其东侧（危海）在从北面看时位于右侧——而相位、地照、食、天气导致的变暗与发红，以及圆面接近地平线时的增大，都叠加在其上。Setup 从下载的图像把贴图烘焙为 `T_DreamMoonMap`（1024 x 512，经降采样平均，其明亮高地约为 1，月海约为其 0.6，块压缩并带 mip）：`-MoonMap=<path>`，默认 `<project>/Saved/MoonSource/lroc_color_2k.jpg`；若没有图像，Setup 保持贴图原样（`-ForceMoonMap` 会重新烘焙）。图像本身不属于插件；贴图才是。风格的 `MoonFace`（1）决定贴图绘制月面的多少；为 0 时由程序化月海代替。

<a id="milky-way"></a>

## 银河

在星空背后，穹顶把银河画在同一个天球上，因此它随星星一同转动，并因纬度、季节与时刻而处在应有的位置（北半球夏夜它低悬南方，亮核位于人马座，冬夜则是更暗的英仙座与御夫座一段）：一条向中心逐渐变宽变亮的带，中心周围是核球，聚集成星云，被尘埃带与大暗隙分割，靠近中心呈暖白色，沿旋臂则更冷，南方还有麦哲伦云。它由噪波生成，而非照片：Setup 将其烘焙进 `T_DreamMilkyWay`（银经银纬 2048 x 1024，尘埃的深度存在其 alpha 中）。它只在暗夜中显示——从太阳在 `ShowsBelow`（-10 度）时开始，到 `FullBelow`（-18）时完全显现——而月光（`MoonWash`：高悬的满月会留下约 8%）、城市灯光（`CityWash`：穹顶的光污染会留下三分之一）、霾、雾和云都会使它变淡（即下方的夜空占比）；`UDreamSkySubsystem::GetMilkyWayVisibility` 决定显示多少。它在任何云层外观下看起来都一样。风格的 `MilkyWay` 设定它的亮度（`Intensity`，随星星的夜间强度曲线）、它的 `Contrast`、它的 `Dust` 尘埃带有多暗、它的 `Saturation` 与 `Tint`；天空修饰器的 *Milky Way* 会对它进行缩放。它在穹顶中与星星一同被读取，一次纹理采样，不显示时不产生开销。

<a id="the-weather-over-the-night-sky"></a>

## 夜空之上的天气

天气的霾、雾和云以一个比例遮蔽整个夜空（`UDreamSkyStyle::NightSkyThrough`、`UDreamSkySubsystem::GetNightSkyThrough`）：星星、银河、极光、流星与卫星以及夜光云都按该比例画得更暗，月面与月晕在完全遮蔽时降到自身的 `MoonThroughHaze`（0.6）——在沙尘暴中是一轮暗淡的月面，还要叠加穹顶自身霾已遮挡的部分。霾留下 `(1 - haze)` 的 `NightSkyHazeExponent` 次幂（2：0.3 的轻霾留下一半天空，0.95 的沙尘暴几乎一点不留）；天气的雾和云量在最浓时再各取走 `NightSkyFogHides`（0.9）与 `NightSkyCloudHides`（0.4）（云本身还会遮住其背后的东西）。月光也随之变化：在开阔天空下径直穿过霾与雾的那部分（`FDreamSkyLighting::MoonShadow`）仍会投下月影；其余部分散布到整个天空，于是月光降到自身的 `MoonThroughHaze`，其光源向 `MoonDiffuseSourceAngle`（20 度：阴影变模糊）展宽，其阴影逐渐消失，在密云或沙尘暴中完全不见。透过尘埃，月亮会变红——其月面、月晕与月光取用 `MoonDustTint`，直到霾将它遮住为止（尘埃先吸收蓝光）；雾的水滴则让它保持白色。

<a id="the-earths-shadow"></a>

## 地球的阴影

日落后，背向太阳的低空处于地球自身的阴影中：沿那侧地平线有一条蓝灰色的带，随着太阳下沉升到约两倍于太阳俯角的高度，其上方是粉色的维纳斯带，那里的空气仍被染红的太阳照着；太阳落到约 9 度以下时消失。物理天空本身就有它们（天空查找表的遍历不会照亮处于行星阴影中的空气），所以只要 grade 的 `GradientBlend` 为 0，它们就会显示。在风格自身的渐变之上，风格的 `EarthShadow` 会在渐变所及的范围内绘制它们：`ShadowTint` 与 `BeltTint` 与渐变相乘，`Height` 是阴影顶端所在的太阳俯角（2，与物理天空一致），`Strength` 是强度。

<a id="noctilucent-clouds"></a>

## 夜光云

在高纬度夏夜的深暮光中，约 82 km 高处稀薄的银蓝色云在太阳落下的方向低低发亮，它们在下层空气已日落很久之后仍被照亮：穹顶在同样高度的壳层上绘制它们，那里射向它们的光线仍能越过下层空气，呈带状（`BandSpacing`，50 km），断续而摇曳，上面有波状起伏（`BillowSpacing`，9 km），并漂移（`Drift`，0.05 km/s），朝向太阳处最亮，靠近地平线处更密。在真实模式下，它们从 `StartLatitude`（45）开始出现，到 `FullLatitude`（52）完全显现，到 `EndLatitude`（72）逐渐消失，南或北，在该半球仲夏 `SeasonFullDays`（35）以内，到 `SeasonEndDays`（65）消失；在艺术模式下则由 `ArtisticPresence` 决定。它们在太阳落到 4 至 17 度以下时显示，7 至 13 度时完全显示（`UDreamSkyStyle::NoctilucentTwilight`），亮度为风格的 `Noctilucent.Brightness` 在穹顶度量下的值，在任何外观下都相同；天空修饰器的 *Noctilucent* 可让它们出现在任何地方（展示关卡的傍晚从 17:30 到 20 都有）。

<a id="meteors-and-satellites"></a>

## 流星与卫星

在暗夜中，穹顶会绘制流星：沿大圆的短促光迹，头部最亮，尾迹在后方渐隐，在一秒之内闪亮并熄灭——偶发流星来自任意方向（`SporadicPerHour`，8），而年度流星雨按世界日期从群星间的辐射点向外划过（象限仪座、天琴座、宝瓶座 η、英仙座、猎户座、狮子座和双子座流星雨，各有其峰值日期与辐射点，并在 `WidthDays` 范围内衰减；出现率为其天顶每小时出现率乘以辐射点的高度，辐射点在地平线以下时为零）。`RateScale`（3）会乘以所有出现率——真实的流星对游戏来说太稀疏了——天空修饰器的 *Meteors* 会再对它们进行缩放（展示关卡的晴夜有一场十倍规模的流星暴）。日落后仍被太阳照亮的卫星，在约 550 km 高处沿大圆穿越，用时约五分钟（`SatellitesPerHour`，12），在途中逐渐隐入地球的阴影，正如真实的过境一样。`Brightness`、`Color`、`TrailLength` 与 `SatelliteBrightness` 设定它们的外观；它们以真实秒数绘制，位于云和月亮之后，不计入天空光照。`UDreamSkySubsystem::GetMeteorShower` 显示该日期哪个流星雨处于活动状态及其强度，`GetMeteorRate` 显示当前每小时绘制多少颗流星；风格的 `Meteors.Showers` 是该列表。`DreamSky.Meteors <scale>` 无论风格如何设定都会缩放出现率（100 会让天空满是流星；-1 = 采用风格的值）。
