---
title: Sequencer 与离线渲染
description: 时间与天气轨道，以及用于 Movie Render Queue 的电影模式。
---

<a id="sequencer"></a>

## Sequencer

模块 `DreamWorldSequencer`（轨道编辑器位于 `DreamWorldPlayEditor`）；在关卡序列中添加 *+ Track ▸ Dream World*：

* **Time of Day** — 该分段的 `Hours` 曲线（0–24，超出部分延续到之后的日子，起点为时钟的开始日期或分段自身的 `Date`）在其激活期间设置世界时钟。此期间时钟不会自行运行（`BeginExternalDrive`）；播放时会在该处运行它，因此整点事件会触发；拖动时间轴或切段则会使其跳转。
* **Weather** — 分段分为三种：**预设**（激活期间按其权重强制生效；分段的缓动即过渡，重叠两个即可交叉淡化，下方轨道优先）、**通道**（每个天气通道一条曲线；只有打过关键帧的才生效）、**闪电**（每个关键帧一次闪电，其值为强度，位于 `Location` 相对于视角或世界位置，每次播放的散布方式相同）。它们经过天气的修饰器栈（`UpdateModifier` 为每个序列实例的每个分段保留一个修饰器）：轨道本身不保存任何天气。
* **离线渲染。** `DreamWorld.CinematicMode`（默认 -1：当 Movie Render Queue 渲染驱动帧时开启；1 始终开启，0 从不开启；`SetCinematicModeOverride`）：每一帧都是完整更新，任何地方都没有缓动——天空光照直接跳变，视角探测投射完整的一轮——因此每个渲染出的帧都独立成立。

多人游戏尚未实现；时钟的驱动与修饰器是状态存放的唯一位置，已为此做好准备。
