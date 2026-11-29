---
title: 风调试视图
description: 覆盖项、箭头场、切片与全局距离场。
---

风的控制台变量会覆盖其项目设置以进行 A/B 测试，并绘制其所持有的内容。每条命令也都列在[控制台参考](../tools/console.md)中。

<a id="overrides"></a>

## 覆盖项

`DreamWind.Enable 0|1|-1` 和 `DreamWind.Volume 0|1|-1` 覆盖这些设置（-1 = 项目设置）；`DreamWind.TimeScale` 缩放风的时间（0 冻结）。

* `DreamWind.Occlusion 0|1|-1` 为所有使用方关闭地形风图的风影（用于计时或对比）；`DreamWind.RuntimeTerrain 0|1|-1` 运行时地形风图（关闭：回到烘焙风图）。
* `DreamWind.Fluid 0|1|-1` 流体（0：残余体积），`DreamWind.Fluid.DistanceField 0|1|-1` 其来自全局距离场的壁面（0：地形风图的高度），`DreamWind.Fluid.Stats` 回读体积并记录最大偏差与平均偏差、壁面以及任何 NaN。
* `DreamWind.Explode x y z [radius] [strength] [duration]` 在该处爆炸；`DreamWind.Rotor x y z [radius] [thrust] [reach] | off` 悬停旋翼的下洗气流；`DreamWind.SetWind speed [gust] [turbulence] [yaw]` 立即设置全局风。

<a id="arrow-field"></a>

## 箭头场

* `DreamWind.DebugDraw 1` — 体积窗口、源（球体 / 庇护盒）、全局箭头；`2` — 还包括**箭头场**；`3` — 仅箭头场。
* 箭头场是**固定在世界空间中的 3D 晶格**（在 X、Y 和 Z 上锚定于世界原点），只绘制**玩家相机**（编辑器中为视口相机）`DreamWind.DebugDraw.Range`（cm，默认 2000）范围内的单元格——在其中走动时箭头保持不动。每个单元格是一个 CPU 采样（解析 + 地形 + 源，即布料和玩法看到的结果）：箭头指向风的方向，其长度为 `Speed × DreamWind.DebugDraw.Scale`（默认每 cm/s 0.25 cm），其颜色为 `DreamWind.DebugDraw.Color`——`0` 速度色带蓝 → 绿 → 黄 → 红，直到 `DreamWind.DebugDraw.MaxSpeed`（1500），`1` 方向色相（与 `M_DreamWindDebug` 相同的色轮），`2` 阵风系数（蓝色为平静 → 白色 → 红色为阵风）。平静的单元格（庇护所、涡旋的中心）绘制为点。
* `DreamWind.DebugDraw.Spacing`（默认 250 cm）在范围需要超过 4096 个单元格时会自动加宽；`DreamWind.DebugDraw.Field3D 0` 则改为给出一张或多张平面片——从世界 Z `DreamWind.DebugDraw.Height` 向上的 `DreamWind.DebugDraw.Layers` 个平面。

<a id="slices"></a>

## 切片

切片可以在 3D 视图和截图中看到，而箭头不能。`DreamWind.Slice <mode> [height] [size] [yaw]` 在相机下方铺设一个平面（`ADreamWindSliceActor`，也可放置）：`0` 整个风（色相 = 方向，亮度 = 速度；运行处为运行时地形风图），`1` 仅烘焙地形风图（灰色 = 其风影留下了多少风，实体内部为红色，使风加速处偏暖，使风减速处偏冷），`2` 仅动态体积（其残余——流体的偏差——近处窗口的边缘，流体壁面为灰色），`3` 引擎的全局距离场（表面上为红色，靠近表面为白色，较远为蓝色，视图没有数据处为品红色），`4` 仅运行时地形风图（同 `1`），`5` 流体压力在散度上留下的部分（黑色为无，红色为速度的 5 %，黄色为 10 %；壁面为灰色；它会打开 `DreamWind.Fluid.ShowDivergence`）。一个 yaw 会将平面立起，位于相机前方 15 m，横跨该 yaw。`DreamWind.Slice off` 将其移除。

`DreamWind.TerrainFactor x y` 打印某一点上风有多少到达顶面，依据运行时地形风图的 CPU 网格（1 为开阔，小于 1 为背风，大于 1 为山脊），并给出该处的加速、风影高度与顶面。

<a id="global-distance-field"></a>

## 全局距离场

渲染器仅在有东西使用全局距离场时才保持其更新：Lumen *with software tracing*（使用硬件光线追踪时 Lumen 从不请求它）、距离场 AO，或读取它的材质或 Niagara 系统。`DreamWind.DistanceField 1` 代表风请求它（`r.AOGlobalDistanceField.DetailedNecessityCheck 0` 和 `r.GlobalDistanceField.DetailedNecessitySufficient 1` 在请求期间生效，之后恢复）；项目仍需要 *Generate Mesh Distance Fields*。`DreamWind.Gpu.DistanceFieldProbe` 在风场测试关卡上检查它。
