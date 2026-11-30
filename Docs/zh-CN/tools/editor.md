---
title: 编辑器工具
description: Dream World 工具栏菜单、云绘制和配置。
---

<a id="the-toolbar"></a>

## 工具栏

在关卡编辑器工具栏上的一天时间滑块旁，是 **Dream World** 菜单：

| 条目 | 作用 |
| :-- | :-- |
| 一天时间 | 跳转到黎明、清晨、正午、下午、黄昏或夜晚（滑块可拖动调节） |
| 天气 | 强制切换到一个天气预设（两秒过渡），或 *Back to the Schedule* |
| 云外观 | 为每个天空设置 `DreamSky.CloudRender.Look`：每个天空自身的、卡通、写实、手绘 |
| 质量 | `r.DreamWorld.Quality`：跟随引擎的可扩展性，或从低到电影级 |
| 调试视图 | 插件的调试视图，可切换：它的每个 `...Debug` / `...DebugDraw` 控制台变量（按名称查找，因此新增的也会出现） |
| 绘制云量... | 打开云绘制选项卡 |
| 风 | 重新捕获视图周围的障碍物（`MarkObstaclesDirty`，在移动建筑之后）；烘焙关卡的地形风图 |
| 配置 | 保存和切换整套设置（见下文） |
| 演示地图 | 打开展示关卡和测试地图 |
| 项目设置 | 插件的每个设置页面 |

<a id="painting-the-cloud-cover"></a>

## 绘制云量

*Dream Cloud Paint* 选项卡从上方俯视显示关卡的绘制内容，上方为北，每 5 km 一条线，视口显示为一个点和它的朝向。*Add to Level* 会在视图上放置一个 `ADreamCloudPaint`，并在 `/Game/DreamWorld/CloudPaint` 中新建一幅绘制（*New Painting* 会为没有绘制的绘制 Actor 添加一幅）。拖动可绘制云，按住 Shift 拖动可擦除（恢复天气自身的云量），按住 Ctrl 拖动为晴空；模式、笔刷半径（km；滚轮也可调整其大小）和强度位于画布上方，*Clear the Painting*、*Overcast Everywhere* 和 *Clear Sky Everywhere* 用于填充它。每次笔画为一次撤销；绘制时天空和雷达会同步跟随。内容浏览器也可创建绘制（*Dream Cloud Painting*）。

<a id="configs"></a>

手绘的云默认按美术的意图处理：一条云带或一片云层按自己的云量合拢成层积云，画成什么样就是什么样。下笔前勾上 *Convective*（对流），
画出来的就是浓积云：这些云会和周围的云量比较，和天气区里的阵雨一样处理，所以晴空里的一条窄云带会立成一排云塔
（`UDreamCloudPainting::Convective`；代码里用 `PaintAt` 的 `bConvective`）。

天气读取手绘时会在约 2–3 km 的范围内做平滑，这正是云形成单元的尺寸：小于这个尺寸的手绘细节会被抹平（云本来也画不出更细的东西，
而画得比一个单元还锐利的小块，边缘会打卷）。玩法查询也按同样的方式读取（`UDreamCloudPaintComponent::SampleSmoothed`），
所以画的是什么，`SampleWeather` 查到的就是什么。

## 配置

一个 **`UDreamWorldConfig`** 资产是一整套插件设置，可一次性还原：插件的每个项目设置对象（其某个模块中的任意 `UDeveloperSettings`，通过反射查找——之后添加的设置无需在此改动即可包含）、插件中高于其可扩展性级别且偏离默认值的控制台变量，以及世界所呈现的内容（一天时间、天气；模块通过 `UDreamWorldConfig::RegisterWorldState` 添加自己的内容）。`Capture` 从当前生效的内容填充它，`Apply` 将其还原（只还原有差异的部分，每个设置都会像在项目设置中编辑一样进行通告；插件中从控制台设置的其他控制台变量会回到它之下时的状态；天气会被强制切换），`DescribeDifferences` 列出有差异的内容。菜单中：*Save Current as New Config...*、*Update ... from Current* 和 *Log Differences from ...*（最后应用的配置）、*Write Current Settings to the Project*（项目的配置文件），以及本次会话要应用的每个配置。游戏也可以在运行时切换配置（`Apply` 可被蓝图调用）。
