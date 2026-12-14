---
title: 从别的插件或项目使用 DreamDynamicWorld
description: DreamDynamicWorldInterface 模块是插件里唯一供其他代码依赖的部分：它提供什么、怎样依赖它、以及它不包含什么。
---

## 只依赖一个模块

别的插件或游戏读时间、天气、地面和风，以及把自己的遮蔽物、房间、人群和脚印告诉世界，都通过
**`DreamDynamicWorldInterface`**，不经过插件的其他部分。它的头文件不出现插件自己的任何类型（接口有自己的
`DDW` 前缀：`UDDWInterfaceSubsystem`、`FDDWWeatherSample`、`FDDWHandle` 等），所以插件内部的改动不会波及使用它的代码。

```csharp
// YourModule.Build.cs
PrivateDependencyModuleNames.Add("DreamDynamicWorldInterface");
```

```json
// YourPlugin.uplugin
"Plugins": [ { "Name": "DreamDynamicWorld", "Enabled": true } ]
```

```cpp
#include "DreamDynamicWorldInterface.h"   // 全部内容：子系统、函数库、类型、风的快照
```

**版本。** `DREAMDYNAMICWORLD_INTERFACE_VERSION`（3）是编译时所用头文件的版本；
`UDDWInterfaceLibrary::GetInterfaceVersion()` 是运行中模块的版本。版本只增不减：第 1 版提供的东西会一直保留（插件的测试锁住了它的每个函数、参数、事件和字段），新增的都是新东西。
第 2 版新增：强制天气、压低风、季节覆盖驱动插件自己的外观、`DDW_Season` 参数和 `SampleWater`；还要能对着第 1 版编译的代码，
把这些放在 `#if DREAMDYNAMICWORLD_INTERFACE_VERSION >= 2` 里。第 3 版新增 `GetSunDiskDirection`：天空里看到的日盘方向，
天空修改器可以把它和照亮场景的太阳（`GetSunDirection`）分开；用它时写 `>= 3`。

**没有本插件时。** 要在有无 DreamDynamicWorld 时都能编译的代码，在插件存在时于自己的 `Build.cs`
里定义一个自己的宏（怎么判断由项目自己决定，比如看插件目录是否在自己旁边），把用到接口的地方放在宏里：

```cpp
#if DDW_INSTALLED
    if (UDDWInterfaceSubsystem* DDW = UDDWInterfaceSubsystem::Get(this))
    {
        Wetness = DDW->SampleSurface(GetActorLocation()).Wetness;
    }
#else
    Wetness = 0.0f;   // 项目自己的简单替代
#endif
```

**时机。** 模块在 PreDefault 阶段加载，比它更早运行的模块代码（PostConfigInit、自己的 PreDefault）不能调用它。
子系统每个世界一个（游戏、PIE 和编辑器世界；预览和非活动世界没有）：从 `BeginPlay` 起获取，或在世界子系统的
`Initialize` 里先调用 `Collection.InitializeDependency<UDDWInterfaceSubsystem>()` 再获取。除下文的
`FDDWWindSnapshot` 外，所有接口都只能在游戏线程调用。

## 读取

`UDDWInterfaceSubsystem::Get(WorldContextObject)`（蓝图：*Get Dream Dynamic World*）：

| | |
| :-- | :-- |
| 时间 | `GetDateTime`、`GetTimeOfDay`（小时）、`GetTimeScale`、`IsClockRunning`、`GetDate`（历法的年、月、日、星期及其名称）、`SetTimeOfDay`、`SetDateTime`（跳变）、`SetTimeScale`、`PauseClock(Source)`、`ResumeClock(Source)` |
| 外部时钟（C++） | `BeginExternalDrive(Driver)`、`DriveWorldSeconds(Seconds)`、`EndExternalDrive(Driver)`、`GetWorldSeconds`：只要有驱动者在，过场或游戏自己的时钟就接管时间 |
| 太阳与季节 | `GetSunDirection`（指向照亮场景的太阳）、`GetSunDiskDirection`（指向天空里看到的日盘；第 3 版）、`GetSunElevation`（度）、`IsDaytime`、`GetDayPhase`（白天、黄昏、夜晚，三者和为 1）、`GetSeason`、`SetSeasonOverride(Source, Season)`、`ClearSeasonOverride(Source)`、`SetSeasonOverrideDrivesLooks(bDrive)` |
| 天气 | `SampleWeather(Position)`（云量、雨、雪、冰雹、雨夹雪、雾、沙尘、闪电、温度、湿度、露天程度等）、`GetTemperatureAt`、`GetExposureAt`（1 露天，0 有遮盖）、`IsSheltered`、`GetWeatherName`、`GetWeatherDisplayName`、`IsWeatherActive`、`StrikeLightning(Location, Intensity)`（脚本或剧情要的雷击，不论天气）、`IsDrawingLeaves`、`SuppressLeaves(Source, bSuppress)`、`ForceWeather(Source, Weather, TransitionSeconds)`、`HoldWeather(Source, TransitionSeconds)`、`ClearForcedWeather(Source, TransitionSeconds)`、`IsWeatherForced` |
| 地面 | `SampleSurface(Position)`（湿度、积水、积雪、沙尘、冰、霜、雾凇、冰雹、淹水）、`GetSnowDepthAt`（厘米）、`GetGripAt`（0 冰面 .. 1 干地）、`SampleWater(Position)`（湖、池塘：水面、该点在水下多深、水底、浑浊度、水位） |
| 风 | `SampleWind(Position)`、`SampleWindVisual(Key, Position)`、`GetGlobalWind`、`CaptureWindSnapshot`、`SetWindScale(Source, Scale)`、`LockWind(Source, Direction, Speed)`、`ClearWindModifier(Source)`、`IsWindModified` |
| 一次全取 | `GetWorldState()`：时间、季节、太阳、视角处的天气与地面、全局风、视角在室内的程度；每帧第一次调用时算出，本帧内复用 |

**时钟。** `SetTimeScale(Scale)` 是每真实秒对应的游戏秒数（1 为真实时间，72 为 20 分钟一天），须大于 0，最大 14400；
0 或负数不做任何改变。`PauseClock(Source)`：只要有任一来源暂停，时钟就停住；同一来源暂停多次只算一次，所有来源都调用
`ResumeClock` 后时钟才继续走（跳变仍会移动时间）。外部驱动期间（`BeginExternalDrive`）时钟会自动停止自行走动，所有驱动者结束后恢复。
可以同时有多个驱动者，但它们不会合并：时间就是最后一次 `DriveWorldSeconds` 给的值，所以同一时间只让一个来驱动。

**季节**是 0 到 4 循环的数：0 是春季正中，1 夏季，2 秋季，3 冬季。按气象季节划分，每季为从 3 月 1 日起的四分之一年
（北半球春季为 3 至 5 月），数值随日期直线变化：每季正中（该季首日后八分之一年，约 4 月 15 日、7 月 15 日、10 月 15 日、
1 月 15 日）为整数，3 月 1 日为 3.5。算法是：自 3 月 1 日起经过的年份比例（按该年 365 或 366 天）× 4 − 0.5，绕圈取值。
它不在整数处停留：要在季节中间停住或别的过渡形状，由使用方自己做。南半球（时钟纬度小于 0）错开半年（+2）。
取值总在 [0, 4)，永远不返回 4。

`SetSeasonOverride(Source, Season)` 让 `GetSeason`（以及 `GetWorldState`）不论日期都给出指定季节，取值绕进 [0, 4)；
多个来源同时覆盖时取最后设置的那个，同一来源再设一次就成为最后一个。`ClearSeasonOverride(Source)` 撤销它：恢复之前设置的那个，
或回到按日期的季节。**默认情况下覆盖只改接口报告的值**（和第 1 版一样）：插件自己随季节变化的外观仍跟随日期。
`SetSeasonOverrideDrivesLooks(true)` 让它们也跟随覆盖——吹起的落叶的多少和颜色、环境声的季节——只要有覆盖在；`false`
把它们交还给日期。天气排程、温度和太阳轨迹始终跟随日期：要连这些一起改，就设日期（`SetDateTime`）。

**强制天气。** `ForceWeather(Source, Weather, TransitionSeconds)` 在 `Source` 要求期间把天气定为某个预设，不管排程怎么说：
`Weather` 是预设的资产名（`WP_Rain`，与 `GetWeatherName` 给的一样）或对象路径，或 `None` 表示没有天气——每个通道都是晴好时的默认值，
没有雨、雪、冰雹、雾和闪电（此时 `GetWeatherName` 返回 `None`）。插件自己的天空、天气效果、地面和水都跟着它。同一来源只算一次；
多个来源时显示最后设置的那个，`ClearForcedWeather(Source)` 恢复之前设置的那个，或回到排程。`HoldWeather(Source)` 把当前显示的天气定住。
变化在 `TransitionSeconds`（真实秒，0 为立即）内过渡。名字找不到时返回 `false`，什么都不改。插件的控制台命令 `DreamWeather.Set`
也是同样的强制：谁最后设置谁生效，直到另一个被清掉。

**压住风。** `SetWindScale(Source, Scale)` 在 `Source` 要求期间把全局风压到其速度的 `Scale`（0..1）倍——0 为无风；各来源的倍数相乘。
`LockWind(Source, Direction, Speed)` 把风向和风速（cm/s）定住，不管天气这期间怎么变；多个锁定时最后设置的生效，倍数在其上再乘。
`ClearWindModifier(Source)` 撤销该来源的要求。阵风和湍流随速度一起变。从下一帧起，`SampleWind`、`CaptureWindSnapshot`（仍逐位一致）、
`GetGlobalWind`、`GetWorldState` 和插件画的东西都读修改后的风；风源、冲击和移动体照样吹。

**水。** `SampleWater(Position)` 说明一个点是否在插件某个水体的上方或水中（在其范围内的水体里取水面离该点最近的那个），
是的话给出水面高度、该点在水面下多深、水底高度、浑浊度和相对平常的水位。没有插件的水模块时就没有水。

**落叶。** 风大时插件的天气效果会在视角周围吹起落叶，秋天更多。`IsDrawingLeaves()` 表示现在是否正在画；
`SuppressLeaves(Source, true)` 在任一来源要求时不画（同一来源只算一次），供自己画落叶的游戏使用，`SuppressLeaves(Source, false)` 撤销。

**两种风。** `SampleWind` 是给玩法用的风：全局风、阵风、地形背风区和当前的风源，房间里无风。它只由世界时间在
CPU 上算出，所以在每台机器上、读档后、无论摄像机在哪都一样。`SampleWindVisual` 再加上 GPU 风流体对墙和移动体的反应
——涡旋、尾流、栅栏后的静风——晚两三帧回读，每个 `Key` 一个点、每帧最多 16 个：用于声音、摄像机和纯视觉，绝不用于玩法。
下面的遮蔽盒只让后者变静：拱廊下玩法风仍是露天的风。需要玩法上感受到静风的地方（有顶的市场），把它注册成房间，
`SampleWind` 能看到房间。

**在其他线程上。** 在游戏线程调用 `CaptureWindSnapshot()` 得到 `FDDWWindSnapshot`：它的 `Sample` 和 `SampleMany`
可在任意线程调用，结果与那一帧的 `SampleWind` 逐位相同。拷贝开销很小，持有多久都保持那一帧；默认构造的快照无效，返回无风。

## 事件

子系统上的动态多播委托（蓝图里绑定，或用 `AddDynamic`）：

| 事件 | 时机 |
| :-- | :-- |
| `OnTimeJumped` | 时钟被设置、拖动或读档：立刻重新计算依赖时间的东西 |
| `OnHourChanged(Hour)`、`OnMinuteChanged(Hour, Minute)`、`OnDateChanged(Date)` | 时钟正常走动时（跳变时不发；分钟每帧最多一次） |
| `OnSunrise`、`OnSunset` | |
| `OnTimeEvent(Name, Hour)` | 每天时钟经过用 `RegisterTimeEvent(Name, Hour)` 注册的时刻 |
| `OnWeatherChanged(Previous, Current)` | 以天气资产的名字给出 |
| `OnPrecipitationStarted`、`OnPrecipitationStopped` | 视角处开始/停止下雨、雪或冰雹 |
| `OnLightningStrike(Lightning)` | 闪光：位置、强度、离视角的距离、雷声的延迟 |
| `OnThunder(Thunder)` | 这次雷击的雷声在 `ThunderDelay` 之后传到视角（会吓到人的是声音，不是闪光） |

雷声的 `Loudness` 为雷击强度 × (1 − 0.85 · smoothstep(0, 1, 距离 / 15 km))：近处最响，远处是听力边缘的闷响，
15 km 以外没有雷声。打在视角处的雷与闪光同时响。延迟按世界 tick 的真实秒数计：游戏暂停时雷声会被压住，时钟暂停（`PauseClock`）则不会。

## 告诉世界

每次注册返回一个 `FDDWHandle`，用 `Unregister(Handle)` 撤销（句柄在同一世界内唯一）。在所代表的东西建好或流入时注册，离开时撤销。

**遮蔽物**，`RegisterShelters(Boxes)`：挡住下方天气的盒子（拱廊、公交站、雨棚）。`bWeather`：盒子下面什么都落不进来
（盒内露天程度为 0，在盒外 `FadeDistance` 内过渡），地面保持干燥，粒子停在盒子上。`bWind`：风流体在盒内是静的——只影响流体，
每帧取离视角最近的 `MaxFluidShelters` 个（32，*项目设置 ▸ Dream Wind ▸ Volume ▸ Fluid*）；`SampleWind` 看不到它们（见“两种风”）。
所有盒子进同一张网格，几千个盒子也只需查询某点所在格子里的少数几个。

**房间**，`RegisterRooms(Rooms, Openings)` 和 `SetOpeningOpenness(Handle, Index, Openness)`：带门窗的房间，与插件自己的
[房间和门窗](interiors.md)相同——里面不落雨雪，空气对 `SampleWind` 和流体都是静的，室内视角透过开口听到、看到天气，开着且
`bVentilate` 的开口会通风。它们以插件自己的组件挂在一个隐藏的 Actor 上，适合玩家附近几百个房间的规模。同时一千个以上
需要改成随视角移动只注册附近的房间。

**人群和车流**，`RegisterMoverProvider(Provider)`（仅 C++）：每帧询问的委托，返回离某点最近、不超过给定数量的移动体；它们像插件的
移动体组件一样推动和拖曳风流体，共用同一个 `MaxMovers`。只影响视觉：`SampleWind` 感受不到它们。

每帧调用 **Push Disturbances**（`PushDisturbances(Disturbances)`）上报脚印和车辙，压实积雪和沙尘、搅动水洼。
离视角 51.2 m 以内的接触按距离从近到远处理。启用[交互植物](../surfaces/plants.md)后，同一批输入还会压弯
当前高度层的植物。`Velocity`（cm/s）提供行进方向，`Kind = Wheel` 把接触范围向车轮后方延伸。
地面印记和植物接触每帧各有 256 个名额。

**改变了的墙**，`MarkObstaclesDirty(Bounds)`：盒子范围内有东西建成、倒塌或流入，风会重新查看那里的墙。

**天空的辉光**，`SetSkyGlow(Glow)` 和 `ClearSkyGlow()`：地面的人造灯光把夜晚地平线处的天空照亮多少，0..1，保持到再次设置或清除。
它线性对应天空的光污染：1 是天空自身量度的 0.3，即地平线处能画出的最强辉光；0.5 是 0.15。

## 画质与透风标签

`UDDWInterfaceLibrary::GetQualityLevel(Group)` 返回插件某一组（`Sky`、`Surface`、`Particles`、`Fog`、`Wind`）运行时的画质级别
（0 低 .. 4 电影级），便于自己的效果随之缩放。`GetPassWindTag()` 是风会穿过的 Actor 标签（栅栏、植被：不当作流体的墙），
`SetActorPassesWind(Actor, bPasses)` 添加或移除它。

## 材质和 Niagara

以下资产属于接口的一部分，按路径和名称保持不变：

| | 路径 | 输入 | 输出 |
| :-- | :-- | :-- | :-- |
| 风 | `/DreamDynamicWorld/Wind/MaterialFunctions/MF_DreamWindSample` | `WorldPosition` | `Velocity`（cm/s）、`Gust`、`Speed`、`Direction` |
| 地面 | `/DreamDynamicWorld/Surface/MaterialFunctions/MF_DreamSurfaceSample` | `WorldPosition` | `Wet`、`Water`、`Snow`、`Dust`、`Exposure`、`Ice`、`Frost`、`Rime`、`FrozenWater`、`Hail` |
| 参数 | `/DreamDynamicWorld/MPC_DreamDynamicWorld` | | `DDW_Time`、`DDW_SunDir`、`DDW_Weather0`、`DDW_Weather1`、`DDW_Interior`、`DDW_SurfaceNear`、`DDW_SurfaceFar`、`DDW_Season`、`DreamWind_P0`..`P2` |

参数集里参数的 ID 由名字生成、保持不变，读某个参数的材质会一直读到它。`DDW_Season`（第 2 版）：x 是 `GetSeason` 报告的季节
（0..4，含覆盖），y 是视角处地面的湿度，z 是积水，w 是积雪（各 0..1），每帧写入。在 Niagara 里，**Dream Wind** 数据接口
（`UNiagaraDataInterfaceDreamWind`）提供 `SampleWind(Position)` → `Velocity`、`Gust`；`GetGlobalWind()` → `Direction`、`Speed`；
以及 `SampleWindDeviation(Position)` → `Deviation`（流体额外带来的风，cm/s）、`TopHeight`（该点下方的顶面高度）。

## 第 3 版没有的

天气标签、Niagara 的天气和地面数据接口，以及让 `SampleWind` 看到遮蔽盒，目前都不在接口里。
