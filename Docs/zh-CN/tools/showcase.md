---
title: 展示关卡与测试关卡
description: 展示关卡、玩法展示，以及每个子系统的测试关卡。
---

插件附带一个把所有内容集中展示的关卡、一个较小的玩法关卡，以及每个子系统一个测试关卡。大多数由 Setup 命令行工具（[setup](../getting-started/setup.md)）生成；编辑器的 *Dream World ▸ Demo Maps* 菜单可打开它们。

<a id="showcase"></a>

## 展示关卡

插件所做的一切都集中在一处，便于整体查看：**`/DreamDynamicWorld/Showcase/Maps/Lvl_DreamWorldShowcase`**，由 `-run=DreamDynamicWorldSetup -WorldShowcase` 生成（连同下面的黄昏关卡及其资产）。每次运行都会重新构建，因此在更新插件后重新运行它，以纳入新增的内容。

如果只要修补湿地反光和积雪在场地边缘的接缝，先确认已有原版 `SM_DreamSurfaceGround`，再运行 `-run=DreamDynamicWorldSetup -ShowcaseTerrainOnly -nullrhi`。它从这块 80 米见方的地面读取边界顶点及法线，只重建 `SM_DreamShowcaseFarLand` 和 `SM_DreamShowcaseRoad`，保留两张地图。

<a id="the-set"></a>

## 布景

起伏的地面，以及铺在表面材质之下的铺装广场（地形是软地面，广场是硬地面），广场上有写实道具（石、金属、木）和一组卡通（卡通道具和卡通人物）。再过去是一座可以走进去的**小屋**——石墙，墙内是一个 Dream Interior（对视野、声音、天气和风而言都算室内：雨声变得沉闷）、一个门口（空气可以吹过的开放传送门）、一扇朝外的宽大玻璃窗（光和声音的传送门，但不透空气）、一个雨能感知到的屋顶、桌子上方一盏昏暗的暖灯，让房间在白天和夜晚都能看清——以及门前一个只有屋顶捕获盒才会告知天气的**门廊**。一扇**窗**立在空地上，玻璃上挂着雨；一个**池塘**填满洼地（其边缘沿水线内侧的岸边延伸）；起伏地面上的**树林**有标记为树叶的绿色树冠（雨点在它们上面作响）；一堆**篝火**温暖周围的空气（一个温度体积），并让它周围的地面不积雪、不积水（一个遮罩笔刷）；**板条箱**在大风中滑动、翻倒（`UDreamWindForceComponent`）；前方远处是一片不规则的**雪地**（一个多边形区域）；起点东南方向的**冰雹区**（一个圆形区域）总是下冰雹；第一天的早晨，一场**暴风雨**从西边飘来。覆盖整个布景烘焙的一张地形风图，为屋顶和积水所依循的凹陷提供了风的变化（道具、柱子和板条箱可穿透）。起点前方立着两块屏：天气雷达，旁边是时钟和天气控件的示例卡片（`ADreamWorldWidgetsDisplay`）。北面地平线上绘有一片云层（`CP_ShowcaseClouds` 绘制在 `ADreamCloudPaint` 上，见[绘制云层](../weather/storms.md#painted-cloud-cover)）。

<a id="the-far-land"></a>

## 远景陆地

布景之外，陆地一直延伸到地平线（`SM_DreamShowcaseFarLand`，在地形材质下向外铺展成环状直至 35 km，因此上面会积雪）：它与布景的地面平顺相接，没有落差，向南西南和东北 5–7.5 km 外隆起为近处丘陵（高约 600 m），向西 12–16 km 为中等山脉（高至 1.3 km），向南 24–30 km 为远处山脉（高至 2 km），四周还有低矮山脉封闭地平线。它存在是为了呈现眼睛与陆地之间的东西——空气透视、雾——并且没有碰撞。

<a id="the-day"></a>

## 一天

一天为十二个真实分钟，从 1 月 20 日 8:00 开始（以便雪积下来）。天气是一个每 24 小时重复一次的日程（`UDreamWeatherSelector_Sequence`）：

| 小时 | 天气 |
| :-- | :-- |
| 0–9 | 晴（前一天夜里和清晨） |
| 9–11 | 多云 |
| 11–13 | 雨 |
| 13–15 | 暴风雨（雷） |
| 15–17 | 雨后（`WP_Overcast`，地面仍然湿润） |
| 17–20 | 雪 |
| 20–22 | 沙尘 |
| 22–24 | 晴 |

从 20:00 到 5:00，一个天空修饰器（`DSM_ShowcaseAurora`，天空的 *Conditional Modifiers* 中的一项）点亮极光；天空只有在天黑之后才会显示它。

<a id="the-dusk-level"></a>

## 黄昏关卡

`Lvl_DreamWorldShowcaseDusk` 是同一布景，但会立即以过场模式（不能移动、没有 HUD）播放一段关卡序列：`LS_DreamWorldShowcaseDusk`，二十秒的黄昏入夜（时间轨道，17:00 到 23:00），同时晴空转为雨（天气轨道：晴，然后在四秒内渐入雨）。在 Sequencer 中打开该序列即可拖动浏览。

<a id="looking-it-over"></a>

## 全面查看

一次镜头巡览会在日程的每种天气下停住时钟，并拍摄七个视角——远景、卡通组、小屋内部、门口、池塘、树林、雪地——在暴风雨中还要在小屋旁拍摄龙卷风的五个阶段（单独一张图）——然后强制白天降雪和沙尘、夜间来一场暴风雨（日程里的安排正好相反）、一个下过雨的傍晚之后的冬日清晨和一个晴朗无风的夜晚——黎明时的霜和黑冰、上午晚些时候的融雪，然后是冻雾中的雾凇（`-Parts cold`，单独一张图）——在中午、傍晚、阴天和雾中，从小屋旁（高 9 m，朝西南）观察远景陆地，分别开启和关闭空气透视与高度雾（`-Parts far`），并每三秒为黄昏序列取一帧：`Tools/Showcase/Invoke-ShowcaseTour.ps1 -Project <host>.uproject`，然后是 `python Tools/Showcase/Make-ShowcaseSheet.py <screenshots> <out>` 用于总览（行是天气，列是视角——其中还有绕广场行驶的汽车和行走的人物；寒冷、远景陆地和龙卷风各有单独的图）。巡览就是普通的 `DreamWorld.Script` 文件（`Tools/Showcase/tour_*.dws`：`time`、`move`、`aim`、`fov`、`settle`、`shot` 行）。每次时钟跳变后，它们会等待四秒，让之前天气的雨滴落地；在小屋内，拍摄前等待两秒，让室内曝光稳定下来。`DreamWorld.ShotTour Hours=8/12/16/22` 用关卡的摄像机快速走一圈。`DreamWorld.Showcase.Contents` 和 `DreamWorld.Showcase.DuskSequence` 检查关卡是否包含上述所有内容（龙卷风在巡览拍摄它的那个小时正处于寿命的一半，巡览中记录了它各阶段对应的小时）。

<a id="one-storm-in-a-single-shot"></a>

## 一镜看完一场暴雨

在已编译并装好展示关卡的宿主上运行 `pwsh -NoProfile -File Tools/Showcase/Invoke-ShowcaseFront.ps1 -Project <宿主>.uproject`。脚本启动独立的离屏游戏，以每秒 30 帧记录 55 秒的连续变化。清晨地面干燥，随后起风、飘雨、稳定降雨，转为雷暴，再逐渐放晴。默认将 8 个节点的静帧写入游戏截图目录下的 DreamWorld 文件夹。脚本还会检查地面余水、池塘薄雾，以及天气覆盖是否已解除。

加 `-Capture` 可改为保存 1,650 张有序 PNG。空间有限时，先用 `-ResX` 和 `-ResY` 设置分辨率。旧版 `SHOW_Front*` 素材请另存。`-LinesOnly` 只返回指令序列。如已有不阻塞时间轴的录制工具，可用 `-RecorderCommand` 传入它的控制台指令。

<a id="timing-it"></a>

## 计时

`Tools/Showcase/Measure-ShowcaseGpu.ps1` 在 1920x1080 下于展示关卡上逐个为 GPU 功能计时，每个功能都在固定的视角和天气下进行：表面图、表面材质、拖尾、涟漪、窗玻璃、雨、雪、沙尘和碎屑粒子、云渲染器、光束、极光、星图、镜头光晕、镜头上的水滴和霜、热浪、彩虹和日食。带开关的功能会分别在关闭和开启时计时（其自身的 GPU 事件，或整个帧），有自己渲染阶段的功能则按这些阶段计时；每个数字是 `-Samples`（7）次 ProfileGPU 转储的中位数。它只在 GPU 空闲时启动（通过 nvidia-smi 测得低于 `-MaxBusy`，15 %；在 `-WaitMinutes` 之后放弃，并列出占用 GPU 的进程名称，但不终止任何进程），运行期间采样每个进程的 GPU 使用率，并在运行日志旁写出一个 Markdown 表格：功能、是否默认开启、其开销，以及在此期间 GPU 忙于其他工作的程度。完整一次运行需要几分钟；`-Only Rain,LensFlare -Samples 1` 是快速检查，`-Shots` 为每个功能的视角截图，`-Log` 重新读取一次运行结果。

<a id="gameplay-showcase"></a>

## 玩法展示

`UnrealEditor-Cmd.exe <project> -run=DreamWorldPlaySetup -ShowcaseMap`（在 `DreamDynamicWorldSetup` 之后）写入 `/DreamDynamicWorld/Play/Maps/Lvl_DreamWorldPlay` 以及 `/DreamDynamicWorld/Audio` 下的音频资产：一间小屋（走进去：雨声变闷；站在门口）、一个门廊（头顶有屋顶，四周敞开）、一片树丛（树叶）、一堆篝火（暖空气）、被风吹动的木箱、一场在 6 月 21 日早晨从西边飘来的暴风雨（十点左右覆盖该区域，十二点半前散去）、一个暴风雨生成器，以及向北 7 km 处一片形状不规则的雪原（一个约 7 km 宽、南侧切进一个湾的轮廓区域），其下的地面读取表面贴图，天气每三小时按晴 → 雨 → 暴风雨 → 多云循环。`-ForceAudio` 重新构建图表，`-Force` 构建关卡。

<a id="sky-test-level"></a>

## 天空测试关卡

`/DreamDynamicWorld/Sky/Maps/Lvl_DreamSkyTest`（`-run=DreamDynamicWorldSetup -TestMap`）：灰色地面、基本几何体、天空、随机天气、35 公里外的雷暴区域，以及一台朝西南方向的相机，让日落和暴风雨都进入画面。

<a id="surface-test-level"></a>

## 表面测试关卡

`/DreamDynamicWorld/Surface/Maps/Lvl_DreamSurfaceTest`（`-run=DreamDynamicWorldSetup -SurfaceTestMap`）：顶棚下的人行道，带一个遮蔽盒（其下干燥）、一个由屋顶捕获盒找到的凉棚、一个加热圆圈（一个遮罩笔刷）、一个池塘、一扇窗户、一张在测试区域上烘焙的地形风图（屋顶，以及水洼所依循的凹陷）、写实道具（石头、金属、木头）和卡通道具及一个卡通人物、起伏的地面，以及前方远处一片形状不规则的雪区（一个轮廓区域），其边界在地面上可见。时间表为晴天；用较短的一天（`DreamWorld.DayLength 0.5`）强制天气（`DreamWeather.Set WP_Rain`）来观察它的变化。

<a id="wind-test-level"></a>

## 风测试关卡

打开 **`/DreamDynamicWorld/Wind/Maps/Lvl_DreamWindTest`**（内容浏览器 ▸ 设置 ▸ *Show Plugin Content* ▸ DreamDynamicWorld Content ▸ Wind ▸ Maps；确保视口为 **Realtime**）。它由手工搭建，而非由 Setup 生成，并且所有内容都已连接就绪：

* 一片 9 000 根草叶的 `ADreamWindGrassField`（引擎锥体 + `M_DreamWindGrass`，基于边界的尖端遮罩），绿色尖端随全局风倾斜，并随阵风起伏；
* 一个 `WindDebugPlane`（`M_DreamWindDebug`：色相 = 方向，亮度 = 速度），其上叠加 CPU 箭头网格（`NS_DreamWindDebug`），GPU 树叶（`NS_DreamWindLeaves`）在场地中飘移；
* 四个“山丘”（立方体）和一张烘焙在 `DreamWindGlobal` 上的 `Lvl_DreamWindTest_WindTerrain`，使风在山顶加速并绕其转向；
* 一条 `ADreamWindSourceActor` **风扇通道**（一个带 `Stretch 5` 的方向源：35 m 的射流，箭头显示推力）、一个 **涡旋** 源，以及一个每隔 4 s 发射一次径向爆发的 `ADreamWindImpulseEmitter`——全部在编辑器视口中实时运行，无需 PIE；
* 一座无顶的 **小屋**，带一个 `Shelter` 源（里面的草静止不动，调试地面变暗），以及一条两面墙的 **走廊**，其遮蔽是沿走廊的一条 900 cm/s 风区；
* 一堵实心 **墙**，旁边是一道标记为 `DreamWind.PassThrough` 的 **栅栏**：墙会在其后的草地上拖出一道风影，栅栏则不会；高“山丘”在下风向拖出长长的阴影（地形风图以 512 烘焙，texel 为 39 cm）。

试试：选中 `DreamWindGlobal` 并拖动 *Wind ▸ Direction / Speed / Gust Strength*；输入 `DreamWind.DebugDraw 3` 显示 3D 箭头场（`DreamWind.DebugDraw.Range 3000` 查看更大范围，`.Color 1` 按方向着色）；在某个草实例上关闭 *Wind Volume*，看看仅有解析层时的效果；`DreamWind.Volume 0` 对整个体积做 A/B 对比。PlayerStart 位于风扇通道和小屋之间，因此 PIE 会让你直接落在其中。

三个演示 Actor（`DreamWindDemoActors.h`、`DreamWindImpulseEmitter.h`）是纯 C++，在你自己的关卡中依然可用；运行时不依赖其中任何一个。

<a id="wind-field-test-level"></a>

## 风场测试关卡

`/DreamDynamicWorld/Wind/Maps/Lvl_DreamWindFieldTest` 是生成的（`-run=DreamDynamicWorldSetup -WindFieldTestMap`），用于测量和比较风场本身：平坦地面，带有 40 000 根风草草叶、一栋 10 x 8 x 6 m 的房子、一堵位于其一侧横挡风向的 24 m 墙（在流体中，墙的尾流延伸数十米：它正后方除了 40 m 外的山丘别无他物）、一个下风向的 L 形转角开口、一座锥形山丘、一片每 4 s 发生一次径向爆发（流体中的一次膨胀）的空地、一个在草地上绕行且流体中有身体的行走者（其尾流会分开草）、沿 +x 方向的 900 cm/s 风且没有天气 Actor，以及在其上烘焙的地形风图。其各部分的位置在 `DreamWindTestMap.h`（`DreamWorld::Setup::WindTest`）中。`Measure-ShowcaseGpu.ps1 -Scene WindField` 为其上的风计时（体积更新、风影、运行时地形风图、流体的网格和墙、距离场的更新、体积的材质读取、草）。

<a id="cloud-volume-test-level"></a>

## 云体积测试关卡

`/DreamDynamicWorld/Cloud/Maps/Lvl_DreamCloudVolumeTest`（`-run=DreamDynamicWorldSetup -CloudTestMap`）：云体积的三种外观并排展示——一个盒子、一个球体和一个合并网格；一朵带隧道的卡通云和一朵可飞入并雕琢的写实云；以及高处一座绘制出的城堡；参见 [云体积](../sky/cloud-volumes.md#test-level)。
