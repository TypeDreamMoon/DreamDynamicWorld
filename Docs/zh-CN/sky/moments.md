---
title: 天空时刻
description: 播放一段时间的天空修饰器——任务完成、一段回忆、Boss 登场——以及启动它的各种方式。
---

天空时刻就是播放一段时间的[天空修饰器](modifiers.md)：淡入、保持，然后自己淡出。任务完成时出现八秒彩虹，回忆时天空的可调层变成卡通外观，Boss 在日食下登场、太阳被定在视角正前方。这里的一切在修饰器要求之前都不生效：不播放任何时刻的项目，天空画面与之前完全一致。

<a id="what-a-moment-can-change"></a>

## 时刻能改变什么

除了任何天空修饰器都能改的内容（光照、曝光、雾、穹顶、云；见[修饰器](modifiers.md)），它的 *Settings* 里还有三项专为时刻准备：

* **Directing** — 以不同于风格的方式导演某些效果，每项一个档位：*Realistic*（按世界允许的：天气、地点和日子）、*Enhanced*（更容易出现、稍强一些，但只在可能出现的地方）、*Artistic*（不问天气、纬度和当天的抽签，按画面需要摆放和调整大小）或 *Custom*（按所设字段）。天空把每个效果按修饰器的比例推向它的档位（`GetDirected`）。艺术档的彩虹不论天气都会立在太阳对面。
* **Looks** — 穹顶、云、平面云、星星、极光、镜头光晕和日月可以分别选择 *Toon*、*Realistic*、*Painted*、天空自身的外观（*FollowSky*）或风格的外观（*AsStyle*）。外观在修饰器淡入到一半时切换，或者在 *Look Dissolve Seconds* 内逐像素溶解过去（见下）。多个修饰器设置同一层时，取最后一个生效且已过一半的（`GetLayerLook`）。[大气光学](optics.md)始终保持写实外观。旧资产中的 `Optics` 覆盖值会被忽略，也不会触发或重启溶解。
* **Sun Place** — 把太阳定在哪里：方位（从正北顺时针，*Compass*；或从视角朝向顺时针，*FromView*，随视角转动）和地平线以上的高度。光照、阴影以及一切读取太阳的东西都随之移动，移动比例为修饰器的比例。勾选 *Pause Clock* 时，修饰器在栈里期间世界时钟停住，淡出后继续走。

资产本身还有：*Priority*（越高越晚生效）、*Max Alpha*、*Fade In Seconds*、*Hold Seconds*（完全生效后保持多久再自己淡出；0 为直到移除）、*Fade Out Seconds*、淡入淡出曲线形状，以及 *Look Dissolve Seconds*。

<a id="starting-one"></a>

## 启动方式

| 来源 | 做法 | 是否存进存档 |
|---|---|---|
| C++ 或蓝图 | `UDreamSkySubsystem::PlayMoment(Modifier, HoldSeconds, FadeInSeconds)`（小于 0 用资产自己的；保持 0 则一直到 `RemoveModifier`）。`OnMoment` 会在完全淡入、开始淡出、结束时通知。 | 是 |
| 蓝图，等待结果 | *Play Sky Moment* —— 异步节点，带 *Faded In*、*Fading Out*、*Ended* 三个引脚。 | 是 |
| C++ 或蓝图，手动 | `AddModifier` / `RemoveModifier` / `SetModifierAlpha`（见[修饰器](modifiers.md)）。 | 是 |
| 一个地点 | `ADreamSkyMomentVolume`（盒或球）。*Follow*：在里面完全生效，在外面 *Blend Distance* 范围内淡出。*Play On Enter*：视角进入后播放一次，淡入、保持、淡出照常走完，无论视角是否离开。*Once*：每次游玩只触发第一次。 | 否（地点会再次给出） |
| 过场 | 关卡序列中的 **Sky** 轨道（*+ Track ▸ Dream World*）：每个分段按 *Weight* 乘以分段缓动保持其修饰器，优先级加 *Base Priority*（1000，再加所在行），压在游戏自己的之上。拖动时间轴直接取该时刻的状态。见 [Sequencer](../sequencer.md)。 | 否 |
| 天气 | 天气预设的 *Sky Modifier*，按该天气在视角处的权重保持。 | 否 |
| 条件 | 天空 Actor 的 *Conditional Modifiers*（时间窗口、天气数值、室内）——见[按条件](modifiers.md#by-condition)。 | 否 |

<a id="every-day-at-a-set-hour"></a>

### 每天定点播放

没有单独的调度器：世界时钟的时间事件既能触发别的事，也能启动时刻。给一个时刻登记一个名字，时钟经过它时播放——每天一次，在经过的那一帧：

```cpp
// 开始游戏时登记一次：
UDreamWorldSubsystem* Clock = GetWorld()->GetSubsystem<UDreamWorldSubsystem>();
Clock->RegisterTimeEvent(TEXT("EveningBell"), 18.0f);
Clock->OnTimeEvent.AddDynamic(this, &AMyBell::OnTimeEvent);

void AMyBell::OnTimeEvent(FName Name, float Hour)
{
	if (Name == TEXT("EveningBell"))
	{
		GetWorld()->GetSubsystem<UDreamSkySubsystem>()->PlayMoment(EveningMoment);
	}
}
```

蓝图中：在 Dream World 子系统上调用 *Register Time Event*，绑定 *On Time Event*，再从它调用 *Play Sky Moment*。同一个名字再登记一次会把它挪到新的时刻。

<a id="how-they-stack"></a>

## 叠加规则

栈按优先级从低到高依次生效，每个修饰器作用在缓动后的光照之上、闪电闪光之前。每个来源各自保留条目——脚本、天气、天空 Actor 的条件、时刻体积、序列——所以同一个修饰器来自两个来源就是两条；同一来源把同一个修饰器保持两次只生效一次，取较大的强度。脚本的条目保存在世界快照里（包括淡入淡出中途）；其余的由持有者再次给出。Dream World 面板的 *Moments* 页列出当前的栈，卡片的「原因」会写明是哪个时刻在导演该效果。

<a id="the-looks-dissolve"></a>

## 外观溶解

*Look Dissolve Seconds* 大于 0 时，修饰器改变外观的层会在这段时间内逐像素溶解成新外观（有序图案每帧移动，画面上不会留下网格），修饰器离开时以同样方式溶解回去。溶解期间两种外观都绘制，云只按各外观所需的比例步进各自那部分射线，所以开销大约是两种外观按比例相加。在测试机上 1920×1080 实测，所有层同时从卡通到手绘、停在一半：积云 2.33 ms，旧外观 2.04 ms、新外观 2.29 ms；穹顶 0.22 ms，对比 0.19 和 0.20；屏幕 pass 0.11 ms，对比 0.10。溶解结束后不再绘制任何与之相关的内容。

<a id="the-sample-moments"></a>

## 示例时刻

`UnrealEditor-Cmd <project> -run=DreamDynamicWorldSetup -MomentSamples` 会在 `/DreamDynamicWorld/Showcase/Moments/` 写出三个：

| 资产 | 作用 | 优先级 | 淡入 / 保持 / 淡出 |
|---|---|---|---|
| `DSM_MomentQuestRainbow` | 艺术档彩虹，不论天气。 | 10 | 2 s / 8 s / 4 s |
| `DSM_MomentMemory` | 所有可调层使用卡通外观，颜色收淡（饱和度 0.6），淡入淡出时溶解 2 s。 | 20 | 2 s / 直到移除 / 2 s |
| `DSM_MomentBossEclipse` | 日全食，完全导演；太阳定在视角正前方 15° 高；时钟停住。 | 30 | 4 s / 直到移除 / 4 s |

在运行中的游戏里试一个：`DreamSky.Modifier.Add /DreamDynamicWorld/Showcase/Moments/DSM_MomentQuestRainbow`。

<a id="console"></a>

## 控制台

| 命令 | |
|---|---|
| `DreamSky.Modifier.Add <asset path> [seconds]`、`.Remove`、`.Alpha`、`.Clear`、`.List` | 脚本的栈（见[修饰器](modifiers.md)）。 |
| `DreamSky.LookDissolveSeconds <s>` | 每次层外观的变化（风格的也算）都在这么长时间内溶解；-1（默认）按修饰器的要求。 |
| `DreamSky.LookDissolveHold <0..1>` | 把进行中的溶解停在新外观占这一比例像素处，便于查看或测量；-1（默认）继续走。 |
| `DreamSky.CloudRender.Look <0..2>` | 天空自己的外观（卡通、写实、手绘），供跟随它的层使用；-1 用天空 Actor 的。 |
