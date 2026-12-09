---
title: 控制台命令
description: 按前缀列出插件的每个控制台命令和变量。
---

每个子系统都有自己的控制台前缀。从控制台、ini 文件或设备配置文件设置的变量会覆盖 [质量级别](../quality.md) 所设置的值；大多数 `-1` 值都表示“风格的”或“项目设置”。编辑器的 *Dream World ▸ Debug Views* 菜单会列出每个 `...Debug` / `...DebugDraw` 变量。

<a id="dreamworld--the-clock-and-the-world"></a>

## DreamWorld — 时钟与世界

| 命令或变量 | 作用 |
| :-- | :-- |
| `DreamWorld.Time <hours>` | 跳转到当前日的某个小时（例如 18.5）；不带参数时打印日期和时间 |
| `DreamWorld.Date <yyyy-mm-dd>` | 移动到某个日期，并保留当天的时刻 |
| `DreamWorld.Pause [0\|1]` | 停止或重新启动时钟（不带参数时切换） |
| `DreamWorld.DayLength <minutes>` | 每个游戏日的现实分钟数 |
| `DreamWorld.Transition <hours> [seconds]` | 将时钟向前运行到某个小时 |
| `DreamWorld.CinematicMode` | 电影式更新（每帧完整更新，无缓动）：-1 表示由 Movie Render Queue 渲染驱动帧时（默认），0 表示从不，1 表示始终（[sequencer](../sequencer.md)） |
| `DreamWorld.SharedTargets` | 1（默认）：一次只有一个世界写入共享渲染目标；0：每个世界都写入，以便比较（[共享渲染目标](../world/clock.md#shared-render-targets)） |
| `DreamWorld.Portals <openness> [name]` | 打开或关闭其 Actor 名称或标签包含该名称的门和窗，并列出它们（[房间](../world/interiors.md)） |
| `DreamWorld.Vortex Id X Y Z Radius Strength [Spin] [LeanX] [LeanY] [Speed] [Decay]` | 手动注册或移动旋风（Id 为 0 表示新建一个）（[漏斗云](../sky/clouds.md#funnel-clouds)） |
| `DreamWorld.Vortex.Remove Id` | 移除手动注册的旋风 |
| `DreamWorld.ShotTour Hours=0,6,12,18 Prefix=Day Quit` | 在每个整点将截图保存到 `Saved/Screenshots/DreamWorld` |
| `DreamWorld.Script <file>` | 运行由控制台命令和相机移动组成的脚本（[测试和工具](tests.md#tools)） |
| `DreamWorld.Editor.Snapshot [dir]` | 将编辑器工具（工具栏菜单、云绘制标签页）离屏绘制为 PNG |
| `r.DreamWorld.Quality` | 插件为每个组设置的质量：0 低 .. 4 电影级；-1 表示每个组跟随其引擎可扩展性组 |
| `r.DreamWind.Quality`, `r.DreamSurface.Quality` | 仅设置风和表面贴图的质量（-1 = `r.DreamWorld.Quality`） |

<a id="dreamsky--the-sky"></a>

## DreamSky — 天空

| 命令或变量 | 作用 |
| :-- | :-- |
| `DreamSky.CloudRender.Enable` | 0 表示不绘制积云（天空、高云和雨柱仍会绘制） |
| `DreamSky.CloudRender.Look` | -1 表示每个天空的 `CloudLook`，0 卡通，1 写实，2 手绘 |
| `DreamSky.CloudRender.Downsample` | 横向和纵向每隔这么多像素投射一条光线（1..4；2） |
| `DreamSky.CloudRender.Samples` | 一条光线对云场采样的最大次数（16..512） |
| `DreamSky.CloudRender.History` | 云保留多少先前帧的内容（0.9；0 表示不保留） |
| `DreamSky.CloudRender.Cinematic` | 1：在电影模式下以及由序列驱动时钟时，每一帧都以完整分辨率独立计算 |
| `DreamSky.CloudRender.SunMapSlices` | 太阳贴图级联跨帧重绘时分成多少个切片（6） |
| `DreamSky.CloudRender.Atmosphere` | 1：云的光线穿过空气时使用大气的查找表；0：使用解析大气 |
| `DreamSky.CloudRender.Colours` | 卡通云和手绘云的颜色：0 取自物理天空的光，1 使用风格的曲线；-1 表示风格的 |
| `DreamSky.CloudRender.Debug` | 1 表示云进入天空的位置，2 表示未找到云的光线，3 表示每条光线如何取用之前的帧，4 表示保持静止的抖动 |
| `DreamSky.CloudRender.GroundShadowReference <steps>` | 按每个纹素均匀步进来计算地面阴影，作为太阳贴图的参考 |
| `DreamSky.Clouds.Flat` | 平面云：-1 表示在渲染器不绘制的位置绘制，1 表示代替它绘制，0 表示从不绘制（[平面云](../sky/clouds.md#flat-clouds)） |
| `DreamSky.CloudClearing <scale>` | 缩放太阳和月亮周围云层的消散范围（0 表示无；-1 表示风格的） |
| `DreamSky.SkyLightSource 0..3` | 天空光来源：0 实时捕获，1 变化时捕获，2 固定立方体贴图，3 着色立方体贴图 |
| `DreamSky.SkyDetail` | 天空的附加效果：0 无，1 极光和光晕，2 全部（由质量级别设置） |
| `DreamSky.VolumetricFog` | 高度雾的体积雾：0 关闭，-1 由天空设置（由质量级别设置） |
| `DreamSky.StarField` | 0 风格化散布，1 星表中的星星；-1 表示风格的 |
| `DreamSky.Meteors <scale>` | 缩放流星和卫星的速率（-1 表示风格的） |
| `DreamSky.LightShafts` | 倍增光柱（0 表示不绘制它们） |
| `DreamSky.LightShafts.Samples` | 每条光束射线采集的样本数（4..128；24） |
| `DreamSky.LightShafts.Debug` | 1 用灰色显示每条射线沿途空气获得多少阳光 |
| `DreamSky.LensFlare`, `DreamSky.LensFlare.Preset` | 将镜头光晕乘以该值（0 为无）；强制使用预设：0 无，1 自然，2 变形宽银幕，3 风格化（-1 为风格的） |
| `DreamSky.ScreenDroplets`, `DreamSky.ScreenFrost` | 无论风格如何设置，镜头上都以该强度显示雨滴/霜（-1 为风格的） |
| `DreamSky.HeatHaze`, `DreamSky.Rainbow` | 无论风格如何设置，热浪/彩虹都以该强度显示（-1 为风格的） |
| `DreamSky.SunGlow` | 无论风格如何设置，太阳旁的光晕都以该强度显示；高度曲线、半径和衰减仍用风格的（0 为没有，-1 为风格的） |
| `DreamSky.LogLighting <seconds>` | 每隔这么多秒记录天空应用的光照（0 为关闭） |
| `DreamSky.Modifier.Add <asset \| name> [seconds]` | 淡入一个天空修饰器；现成名称：`Gloom`、`Crimson`、`Clear`、`Aurora`、`City`、`Eclipse`、`BloodMoon`、`ToonSteps`、`ToonSoft`、`PaintedCrisp` |
| `DreamSky.Modifier.Remove`, `.Alpha <asset> <alpha> [seconds]`, `.Clear`, `.List` | 淡出一个、将某个保持在某一强度、淡出所有由脚本控制的修饰器、列出堆栈（[天空修饰器](../sky/modifiers.md)） |
| `DreamSky.SunSplit.Picture`、`.SceneLight`、`.CloudsFog <方位角> <高度角> \| off` | 在修饰器之上把太阳的那一路从太阳所在处偏开；不保存（[太阳的三路](../sky/modifiers.md#sun-ways)） |
| `DreamSky.Conditions.Demo [Off]` | 给关卡的天空设置降雨等级和蓝色夜晚，以试用条件条目 |
| `DreamSky.BakeSky [style]` | （编辑器）在风格旁烘焙该风格供移动端使用的天空表 |
| `r.DreamSky.PhysicalSky` | 1 为来自物理大气的天空，0 为仅来自风格曲线的天空 |
| `r.DreamSky.GradientBlendOverride <0..1>` | 覆盖调色的 *Gradient Blend*（低于 0 时使用风格的） |

<a id="dreamatmosphere--the-air"></a>

## DreamAtmosphere — 空气

| 变量 | 作用 |
| :-- | :-- |
| `r.DreamAtmosphere.AerialPerspective` | 0 会从场景中移除空气透视 |
| `r.DreamAtmosphere.AerialWeather` | 0 使空气透视无论天气如何都保持为晴朗空气 |
| `r.DreamAtmosphere.ForceBakedSky` | 1 从风格烘焙的天空表取天空，与移动端相同 |

<a id="dreamcloud--cloud-volumes"></a>

## DreamCloud — 云体积

| 命令或变量 | 作用 |
| :-- | :-- |
| `DreamCloud.Spawn <realistic\|toon\|painted> <sphere\|box\|blob\|cube\|spheremesh\|/Path/To.Mesh> <x> <y> <z> [size]` | 生成一个云体积（`@<forward> <right> <up>` 将其相对于视图放置） |
| `DreamCloud.Set <property> <value> [name filter]` | 像编辑器那样设置每个云体积的属性，形状变化时重新烘焙 |
| `DreamCloud.CarveView <radius>` | 视图会雕刻其穿过的云（0 为停止） |
| `DreamCloud.Clear`, `DreamCloud.Dump` | 移除所有云体积；记录每个云体积的场、盒体和材质参数 |
| `DreamCloud.Quality` | 0 低 .. 3 史诗（2） |
| `DreamCloud.UseLightMap` | 1 为光照图（默认），0 为朝光源步进以便比较，2..4 为调试视图 |

<a id="dreamweather--weather-fog-and-sound"></a>

## DreamWeather — 天气、雾和声音

| 命令或变量 | 作用 |
| :-- | :-- |
| `DreamWeather.Set <preset> [seconds]` | 强制使用一种天气（`WP_Rain` 或对象路径），直到 `DreamWeather.Clear` |
| `DreamWeather.Clear [seconds]` | 取消强制的天气 |
| `DreamWeather.Forecast [hours] [step]` | 打印未来预定天气 |
| `DreamWeather.Dump` | 打印视图处的每个通道 |
| `DreamWeather.Strike [metres ahead] [count] [interval]` | 无论天气如何，在视图前方生成脚本控制的闪电 |
| `DreamWeather.MarkEdge [channel] [radius m] [step m] [level] [post height m] \| off` | 在点查询跨过某个通道的某一等级处的地面上放置标杆（[它驱动什么](../weather/index.md#what-it-drives)） |
| `DreamWeather.CloudPaint` | 0 忽略关卡的云绘制，以便比较 |
| `DreamWeather.ParticleDensity` | 生成多少天气粒子（由质量等级设置） |
| `DreamWeather.FogBank [density] [clear share]` | 列出雾堤并设置它们 |
| `DreamWeather.TerrainFog [radiation [advection] \| auto \| dump]` | 列出地形雾、保持或释放它们，或转储其单元 |
| `DreamWeather.Fog.Volumetric`, `DreamWeather.Fog.Samples`, `DreamWeather.Fog.Debug` | 步进式或局部雾体积；每条射线的精细步数；1 为层图，2 为雾的不透明度（[雾](../weather/fog.md)） |
| `DreamWeather.Vortex <DustDevil\|Tornado> <x> <y> [intensity] [scale] [dust shade] \| off` | 在那里生成一个旋风（[旋风](../wind/whirlwinds.md)） |
| `DreamWeather.Audio.Dump` | 记录每个天气声部、室外遮挡以及正在传来的雷声 |
| `DreamWeather.Audio.Record <seconds> <name>` | 将游戏音频录制到 `Saved/DreamWeatherAudio/<name>.wav` |

<a id="dreamsurface-and-dreamwater"></a>

## DreamSurface 和 DreamWater

| 命令或变量 | 作用 |
| :-- | :-- |
| `DreamSurface.Dump` | 视图处露天的状态、贴图所在的位置以及每条滴水线 |
| `DreamSurface.At x y z` | 该点处表面的当前状态 |
| `DreamSurface.Remap` | 在下一帧重新积分表面贴图 |
| `DreamSurface.SaveMaps [name]` | 将贴图以 PNG 保存到 `Saved/DreamSurface` 下 |
| `DreamSurface.IntegrateEveryFrame` | 为 1 时每次更新都积分整个内存，用于测量 |
| `DreamSurface.Stamp <x> <y> [radius] [strength]`, `DreamSurface.Walk <x0> <y0> <x1> <y1> [stride]` | 一次打印；一行脚印 |
| `DreamSurface.Walker.Frame [behind] [height] [pitch] [side]` | 把视图放到第一个表面行走器身后 |
| `DreamWater.Bodies [offset cm [turbidity] \| hold \| release]` | 列出水体并设置或保持它们 |

<a id="dreamwind--the-wind"></a>

## DreamWind — 风

| 命令或变量 | 作用 |
| :-- | :-- |
| `DreamWind.Enable`, `DreamWind.Volume`, `DreamWind.Fluid`, `DreamWind.Fluid.DistanceField`, `DreamWind.Occlusion`, `DreamWind.RuntimeTerrain` | 覆盖项目设置：-1 使用该设置，0 关闭，1 开启 |
| `DreamWind.TimeScale` | 缩放风的时间（0 为冻结） |
| `DreamWind.SetWind <speed> [gust] [turbulence] [yaw]` | 立即设置全局风 |
| `DreamWind.Explode <x> <y> <z> [radius] [strength] [duration]` | 一次风的爆炸 |
| `DreamWind.Rotor <x> <y> <z> [radius] [thrust] [reach] \| off` | 悬停旋翼的下洗气流 |
| `DreamWind.DistanceField <1\|0>` | 请求渲染器为风保持全局距离场为最新 |
| `DreamWind.Fluid.Stats`, `DreamWind.Fluid.ShowDivergence` | 记录流体的偏差、壁面与 NaN；把残余散度写入体积供 `Slice 5` 使用 |
| `DreamWind.TerrainFactor <x> <y>` | 该处有多少风到达地面 |
| `DreamWind.DebugDraw` 与 `DreamWind.DebugDraw.*` | 箭头场（[风调试视图](../wind/debugging.md#arrow-field)） |
| `DreamWind.Slice <mode> [height] [size] [yaw] \| off` | 相机下方的调试平面（[切片](../wind/debugging.md#slices)） |
