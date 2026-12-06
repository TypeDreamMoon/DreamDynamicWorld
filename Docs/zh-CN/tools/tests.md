---
title: 测试与工具
description: 自动化测试、测试宿主与测量脚本。
---

<a id="running-the-tests"></a>

## 运行测试

插件的自动化测试运行在**测试宿主**中：一个基于原生安装版引擎的最小项目，其 `Plugins/DreamDynamicWorld` 是插件的 git worktree，因此进行中的工作永远不会进入正在使用的项目，插件会逐个文件构建（`Tools/TestHost/README.md` 说明了如何用 `New-DreamDynamicWorldTestHost.ps1` 创建一个测试宿主）。

```powershell
pwsh -NoProfile -File <host>\Plugins\DreamDynamicWorld\Tools\TestHost\Invoke-DreamDynamicWorldTests.ps1
```

它会构建编辑器目标并无头运行测试（`-nullrhi`、无窗口、低于正常优先级）：默认运行插件拥有的每个前缀，`DreamWind.`、`DreamWorld.`、`DreamSky.`、`DreamWeather.`、`DreamCloud.`、`DreamSurface.`、`DreamAtmosphere.` 和 `DreamWater.`。`-NoBuild` 跳过构建，`-Filter` 选择其他前缀。报告落在 `<host>/Saved/DreamDynamicWorldTests/<stamp>/`（`index.json`、`editor.log`）。退出码：`0` 全部通过，`1` 构建失败或没有运行任何测试，`2` 有测试失败。编辑器用这次运行自己的窗口布局启动（那个文件夹里的一个新文件），所以 Dream World 面板不会打开；加 `-SharedLayout` 则用所有编辑器共用的布局，面板在那里开着时，面板的测试不会开始。结束时会报告有几个测试被开着的面板挡住。在编辑器中，`Automation RunTests DreamWind.`（或任意前缀）会在那里运行它们。需要渲染器的测试（`.Gpu.` 的那些以及少数其他测试）会说明这一点，并在 `-nullrhi` 下不检查任何内容而直接通过；用渲染器运行它们才能让它们真正检查。

<a id="what-they-cover"></a>

## 覆盖范围

`DreamWorld.*` 覆盖时钟（运行、事件、跳变、过渡、快照）、太阳与月亮（艺术化路径；东京的至日正午、春分、悉尼；2026 年的月食与日食用于月相）、恒星的恒星时（历元、两种模式下的某个一月夜晚、每晚四分钟、午夜不跳变）、调度器、参数 id、`DreamWorld.Interior.*`（房间的视角在关闭时以及门和窗打开时，每一处变化都被告知，天气被挡在室内而不会紧贴室外，室内风平静，风从敞开的门吹入而不穿过玻璃窗；带渲染器时 `DreamWind.Gpu.FluidPortals`，流体穿过小屋的穿堂风）以及视角探测（封闭的房间、门廊、开阔处；光线散布于圆形、缓动、传送）。`DreamSky.*` 检查风格的白天是连续的（主光从不跳变，太阳和月亮从不同时发光，曝光缓动），在游戏世界中驱动天空 Actor（跳变时瞬时对齐，时钟运行时缓动，夜间交接）以及室内与闪光照明。`DreamWeather.*` 覆盖选择器（确定性、权重、持久化、季节与半球）、调度表（每个通道都缓动；云在变化前聚集，雨随之而来）、修饰器（淡入淡出、优先级、强制天气）、区域（衰减、优先级、相同优先级的固定顺序，以及天气图的记录在 CPU 上通过共享衰减运行并与点查询一致）、带迟滞的事件、风与天空读取的环境、随高度变化的温度以及冻结线以上的雪、修饰器的快照、庇护所、闪电（打击计数、确定性、避雷针、多击闪光）、下落路径（屋顶、开阔处、没有几何体的庇护所、风、前向偏置、扩散、雨滴自身的线段穿过一阵风）以及 `DreamWeather.FX.*` 由真实天气驱动的雨效。`Automation RunTests DreamWind.` — `DreamWind.Shared.*` 是共享模型上的纯 C++（确定性、跨格胞与时间上的连续性、平静风、源混合，包括喷流与庇护所、打包、地形、遮挡：最大高度图集、采样层级、双向墙体阴影、孔洞/涟漪），`DreamWind.Perf.CpuSample` 为 CPU 采样计时，`DreamWind.Subsystem.TickAndImpulse` 在当前打开的编辑器或游戏世界中用冲量驱动真实的子系统 tick，`DreamWind.Terrain.GridShadow` 是运行时地形风图的 CPU 网格（墙的背风面及其楔形、风转向、未被扫过的格胞）。带渲染器时，在风场测试关卡上：`DreamWind.Gpu.RuntimeTerrain`（GPU 的图中，房屋的背风面出现在楔形所指之处，上风向没有，CPU 网格与之相符，且房屋移动时背风面跟随房屋，仅凭刷新条带即可发现）、`DreamWind.Gpu.Fluid`（在稳定风中，六次读取的平均：空气在房屋的背风面回转，经过其两侧时比开阔处吹得更快，在其两个下风向拐角后方反向旋转，在 L 形的凹处回转而在开阔处不回转，在房屋墙体中保持静止，墙体分别来自距离场——两次，相隔 300 帧——和高度；以及残差散度）、`DreamWind.Gpu.FluidDisturbances`（在无风时：以 3 m/s 行走的物体在身后留下尾流，身前或身旁几乎没有；长墙前的爆炸从开阔一侧冲出，墙后几乎没有；旋翼的下洗流在它下方下沉并在地面四周向外扩散）、`DreamWind.Quality.Tiers`（每个质量级别运行什么）、`DreamWind.Gpu.FluidQuality`（运行时在 epic、high、cinematic、medium、low 之间切换再切回：体积淡入淡出且从不跳变，网格只有在退出后才改变，high 立即使用 epic 的网格，high 和 cinematic 时房屋周围的气流与 epic 时一样，medium 只有一个粗糙网格，low 没有体积也没有运行时地形风图）、`DreamWind.Gpu.FluidPlayInEditor`（游玩会话运行时只有它求解这些体积；回到编辑器后，其中不残留它的任何爆破影响）、`DreamWind.Twister.*`（旋风的风：Rankine 涡、中空上升气流、沿地面的入流，叠加到风上；一个立于 CPU 的风中并位于时钟的登记表中；生成器一年的旋风：相同种子下相同，在其季节和时刻，旋起并消亡）、`DreamWind.Gpu.FluidTwister`（流体围绕尘卷风旋转、上升并被吸入）以及 `DreamWind.Gpu.DistanceFieldProbe`。`DreamAtmosphere.Model.*` 在 CPU 上将共享模型对照闭式解和天空的实际表现进行校验（头顶的透射率、地平线上的红日、地球阴影、表格坐标的双向换算、正午天顶的蓝色约与晴空一样亮、更淡的地平线、太阳周围的霾光、温暖的日落、暮光渐暗至夜且天顶呈蓝色、沿地面的霾：其闭式透射率、蓝色、随距离累积、朝向低太阳时明亮）；`DreamAtmosphere.Gpu.*`（带渲染器时）将 GPU 的表格与空气透视体积对照 CPU 的积分，以及表格只在空气变化时才重建。`DreamSurface.Flood` 仅将洪水对照 CPU 的状态（水下、岸上、池塘旁、湿痕变干、淤泥留存）。表面贴图的洪水没有自己的测试：它们从风的运行时地形风图获取地面高度，而测试世界不构建该图，因此它们在哪里洪水改在展示关卡上检查——强制导览的 `PondReceded` 镜头和洪水后 `DreamSurface.SaveMaps` 的洪水图。

<a id="tools"></a>

## 工具

| 脚本 | 作用 |
| :-- | :-- |
| `Tools/TestHost/New-DreamDynamicWorldTestHost.ps1` | 创建或检查测试宿主（`-WhatIf` 仅报告） |
| `Tools/TestHost/Invoke-DreamDynamicWorldTests.ps1` | 构建测试主机并运行上面的测试 |
| `Tools/TestHost/Take-DreamSkyShots.ps1` | 在天空测试关卡（`DreamWorld.ShotTour`）上每小时截一张图，并生成一张拼接预览图 |
| `Tools/TestHost/Invoke-DreamSkyScript.ps1` | 运行 `DreamWorld.Script` 文件（`-Script`）或若干行（`-Lines`）；`-FixedFps 30` 每帧将游戏时钟推进 1/30 s |
| `Tools/TestHost/Measure-DreamSkyGpu.ps1` | 每种外观、天气和视角下，天穹、天空捕获和云渲染器各自的 GPU 耗时 |
| `Tools/TestHost/Measure-DreamSkyStability.ps1` | 以 `-Speeds`（m/s）飞行视角，并统计天空发生跳变的帧数 |
| `Tools/Showcase/Invoke-ShowcaseTour.ps1` | 展示关卡的截图巡览（[showcase](showcase.md#looking-it-over)） |
| `Tools/Showcase/Make-ShowcaseSheet.py` | 将一次巡览的截图排成拼接预览图 |
| `Tools/Showcase/Measure-ShowcaseGpu.ps1` | 逐个测量各项 GPU 功能的耗时（[showcase](showcase.md#timing-it)） |

游戏窗口脚本在游戏运行期间会拒绝启动，除非指定 `-Force`；`-OffScreen` 会把窗口移出桌面（但仍会渲染）。GPU 数字有多干净只取决于 GPU 本身：同一块 GPU 上运行的其他编辑器或游戏都会体现在这些数字里。

`DreamWorld.Script <file>` 一次运行一行：一条控制台命令，或 `wait <frames>`、`settle [frames]`（直到没有着色器需要编译，然后走那么多帧）、`time <hours>`、`aim <pitch> [yaw]`（或 `aim sun|moon|antisun [pitch offset]`）、`fov <degrees>`（0 会将其还原）、`move <x> <y> [z]`、`rise <dz>`、`home`、`fly <m/s> [heading] [climb m/s]`、`shot <name>`、`frames <name> <count>`、`mark <label>`、`quit`。`time` 会停止时钟（它把小时设为暂停），而 `settle` 和 `wait` 只是让帧流过：要让天气在数小时内逐渐形成（积雪、雾凇、水洼、表面的记忆），就让时钟继续走：`DreamWorld.Pause 0`、`wait <frames>`、`DreamWorld.Pause 1`（如同 `Tools/Showcase/tour_cold.dws` 那样）。
