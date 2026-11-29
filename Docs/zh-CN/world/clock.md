---
title: 世界时钟
description: 世界时间、太阳与月亮、日历、事件以及共享渲染目标。
---

模块 `DreamDynamicWorld`。世界时钟 `UDreamWorldSubsystem` 保存世界时间：以世界自身日历计的双精度秒数；现实时间乘以时间缩放推动它（*Day Length Minutes*，默认 24 = 每个游戏小时对应一现实分钟）。太阳和月亮是它的纯函数：*Artistic* 模式（日出和日落的小时、正午太阳的高度、可选的让月亮始终与太阳相对——每天都一样；星空随该日期和小时的本地恒星时旋转，因此星座在真实的时间升起）或 *Realistic* 模式（纬度、经度、UTC 偏移、日期：NOAA 太阳、带真实相位的低精度月亮；约一度）。设置时间、快照或拖动时间轴会把整个天空精确放到它本应在的位置。

```cpp
UDreamWorldSubsystem* Clock = UDreamWorldSubsystem::Get(this);
Clock->SetTimeOfDay(18.5f);                       // jump (events skipped, OnTimeJumped fires)
Clock->TransitionToTimeOfDay(6.f, 5.f);           // run forward to 06:00 over 5 real seconds
FDreamWorldSnapshot Save = Clock->CaptureSnapshot();   // into a save game; ApplySnapshot on load
Clock->OnSunset.AddDynamic(this, &AMyActor::LightTheLamps);
```

事件（可在蓝图中指定）：`OnHourChanged`、`OnDateChanged`、`OnSunrise`、`OnSunset`、`OnTimeJumped`。其他子系统在时钟的 tick 中按顺序通过 `OnWorldTick` 更新，并通过其调度器（`GetScheduler()`，每帧毫秒预算）分摊偶发的繁重工作。

<a id="calendar-and-events"></a>

## 日历与事件

写实天空可以位于内置城市（`FDreamCelestialSettings::City`：东京、北京、伦敦、纽约、悉尼等三十余个城市，`UDreamWorldCalendar::GetCityPresets`）——应用配置时，其纬度、经度、标准时间和夏令时会写入时钟的设置——也可以位于手动输入的地点。夏令时（`DaylightSaving`：欧洲、北美、澳大利亚东南部、新西兰）在其规则生效期间把时钟拨快一小时，时钟像挂钟一样显示本地时间（`UDreamWorldCalendar::IsDaylightSaving`）。自定义日历（`UDreamCalendarAsset`：其月份的名称和天数、其星期、其纪元、其起算年份；时钟配置中的 `Calendar`）负责给出日期——`UDreamWorldSubsystem::GetCalendarDate` 给出年、月、日、星期几及其名称和时间——而太阳和季节在底层仍按公历年运行。除了小时、日期、日出和日落，时钟还会在每个游戏分钟触发 `OnMinuteChanged`（每帧至多一次），并在经过每个用 `RegisterTimeEvent` 注册的时间（一个名称和一个小时，每天）时触发 `OnTimeEvent`。天气对玩家显示的名称是其预设的 `DisplayName`，可本地化（内置预设的位于命名空间 `DreamWeatherPresets` 下）；`UDreamWeatherSubsystem::GetCurrentWeatherDisplayName` 给出当前天气的名称。

<a id="shared-render-targets"></a>

## 共享渲染目标

在 `DreamWorldSharedTargets.h` 中声明。天气图、表面图、风的影响范围与地形风图，以及云的全景图，都是整个引擎各一份的资产，而每个世界（编辑器的、在编辑器中运行的）都保留自己的时钟、天气、视图和材质参数集合。同一时间只有一个世界拥有它们：优先是游戏世界，否则是第一个在编辑器中运行的世界（模拟也算），否则是编辑器世界；测试或工具自己的世界在提出请求后按其类型参与。每个写入者在绘制前都会询问（`DreamWorld::SharedTargets::FWriter`），并在它们回到自己时（在编辑器中运行结束）重新绘制全部内容。没有这一点，运行会话的地面就会在自己的图与编辑器世界的图之间闪烁。`DreamWorld.SharedTargets 0` 让每个世界重新写入它们，以便比较。

<a id="shared-parameters"></a>

## 共享参数

对于任何材质或角色着色器，共享集合 `MPC_DreamDynamicWorld` 承载光照：`DDW_MainLight`（朝向主光的方向、照度）、`DDW_MainLightColor`（rgb，0 为太阳 / 1 为月亮）、`DDW_AmbientSky / Equator / Ground`、`DDW_DayPhase`（白天、暮光、夜晚权重以及太阳高度角），外加 `DDW_SunDir`、`DDW_MoonDir`（相位，单位为 w）和 `DDW_Time`。在 C++/蓝图中：`UDreamSkySubsystem::GetLighting()`。

<a id="editor"></a>

## 编辑器

关卡工具栏有一个一天中的时间滑块（拖动同时会设置关卡的起始小时，可撤销）；actor 的 *Time Of Day* 作用相同。控制台：`DreamWorld.Time <hours>`、`DreamWorld.Date <yyyy-mm-dd>`、`DreamWorld.Pause`、`DreamWorld.DayLength <minutes>`、`DreamWorld.Transition <hours> [seconds]` 以及 `DreamWorld.ShotTour Hours=0,6,12,18 Prefix=Day Quit`（每小时截图到 `Saved/Screenshots/DreamWorld`，用于对一天进行脚本化检查）。
