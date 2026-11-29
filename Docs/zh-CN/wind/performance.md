---
title: 风性能
description: 世界位置偏移、阴影、Lumen，以及风的开销。
---

<a id="performance-guidance"></a>

## 性能指南

* 风本身开销很低；**世界位置偏移则不是** —— 它每帧都会使虚拟阴影贴图的页面失效。在植被类型/网格体上设置 *World Position Offset Disable Distance*，并注意光线追踪标志是独立的（`bEvaluateWorldPositionOffsetInRayTracing`）。
* **对投射阴影的风动植被的阴影策略**（这些是引擎自带的开关，均为逐组件设置；`ADreamWindGrassField` 在 *Field ▸ Shadows* 下暴露它们）：
  * *World Position Offset Disable Distance* —— 超过该距离后完全不再计算 WPO：远处的草叶停止移动，也不再使 VSM 页面失效。选择摇摆已不可见的距离（草为几千 cm，树木则更远）。
  * *Shadow Cache Invalidation Behavior* —— `Auto` 每帧重新渲染每个移动草叶下方的页面（正确，但会消耗阴影深度时间）；`Rigid` 保留缓存的页面（阴影不再摇摆，也不会重新渲染任何内容 —— 对于阴影本来就是一团模糊的草来说没问题）；`Static` 还会忽略变换变化。
  * 光线追踪阴影：`bEvaluateWorldPositionOffsetInRayTracing` 默认关闭，因此 RT 阴影显示的是未弯曲的轮廓，且不会重建 BLAS；仅对主角级植被开启。
  * Lumen：让实例化草叶不进入表面缓存（见下文）。
* **材质开销实测**（`MaterialEditingLibrary.get_statistics`，SM6，编辑器）：一个普通的 `BasicShapeMaterial` 是 VS 148 / PS 192 条指令。使用默认开关（*Wind Volume* 开、*Wind High Quality* 关）的 `M_DreamWindGrass` 是 VS **427** / PS 247 —— 即整个材质，也就是廉价解析采样 + 地形取值 + 尖端遮罩 + 弯曲 + 颤动。开关带来的差值：*Wind Volume* 关闭 → VS 381（−46：两次体积取值及其遮罩）；*Wind High Quality* 开启 → VS 563（+136：2 个阵风 + 2 个旋度倍频以及垂直湍流）。`M_DreamWindDebug`（在像素着色器中完成廉价采样 + 体积 + 地形，自身约 10 条指令）是 PS 318，因此风函数本身在带体积时约为 110–130 ALU，不带时约为 70–80。这种量级的顶点 ALU 并不是限制植被的因素；阴影和 Lumen 才是。
* 在顶点密集的材质中优先使用廉价采样（3 次噪声求值，不采样纹理）；完整采样 + 体积则留给粒子、布类效果和主角级植被。
* 体积：100 cm 体素下的 64×64×32 覆盖 64 m × 64 m × 32 m，占用 1 MB 和一次 pass；远景层级（4 m 体素，256 m）使两者都翻倍。可在设置中提高分辨率或体素大小；渲染目标会在内存中重新初始化。室内场景请关闭远景层级（`bVolumeFarLevel`）。
* 实测（i9-14900KF，编辑器视口，`ProfileGPU`）：近处体积更新 0.018 ms + 远处 0.022 ms + 两次 0.004 ms 的历史复制 ≈ 两个层级共 **0.05 ms GPU**；`NS_DreamWindLeaves` GPU 模拟 0.015 ms。CPU（`DreamWind.Perf.CpuSample`）：廉价采样 **0.05 µs**，完整采样 **0.09 µs**；每个源额外增加几 ns。
* **Lumen 与实例化风动植被。** Lumen 的表面缓存会为每个 ISM 实例构建一套卡片集，并在相机移动时重新捕获靠近相机的实例；对于成千上万个小的非 Nanite 草叶，这就是每帧用满整个捕获预算（在测试地图上实测：227–300 次卡片捕获，`LumenSceneUpdate` 中 33–70 ms GPU，渲染线程被拖住，沿地面飞行时只有 18 fps）。因此 `ADreamWindGrassField` 在其实例化组件上默认关闭 *Affect Dynamic Indirect Lighting* 和 *Affect Distance Field Lighting*（2 次捕获，0.07 ms，同一位置 120 fps）。你自己的草/植被组件也应照做 —— 开销不在风，而在表面缓存。
