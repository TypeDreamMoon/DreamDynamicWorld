---
title: 交互植物
description: 让草、蕨、芦苇和灌木绕根弯曲，接入脚步、车轮和自己的植物模型。
---

## 先试一丛草

在平地上放一个 **Dream Plant Patch**，进入游戏。也可以在 `Lvl_DreamWindFieldTest` 里靠近
X = 7600、Y = 7200 的空地，逐行执行。走过后等几秒再执行最后一行，观察低草缓慢立起。

```text
DreamSurface.PlantPatch 7600 7200 0
DreamSurface.Walk 7220 7200 7920 7200 35
DreamSurface.PlantPatch off
```

坐标后的可选参数依次是卡通配色（默认 0）、投影（1）、草丛密度（1）。`off` 只移走控制台放的
临时样地。原关卡与示范风场里的草保留原样。草、蕨、芦苇、灌木、地面落叶各用一个实例化组件。
种子决定分布，密度只调整草丛。**Motion Distance** 控制组件的世界位置偏移（WPO）生效距离，默认 5,500 cm。

样地注册时自动请求两张图。自有植物可以在 **项目设置 ▸ Dream Surface ▸ Plants** 打开
**Plant Interaction**，或在 `UDreamSurfaceSubsystem` 上调用 `RequestPlantMotion(this, true)`，
结束时用同一对象和 `false` 释放。申请对象要属于当前世界。`r.DreamSurface.Plants -1` 默认按需启用，
`1` 强制请求，`0` 只保留解析风。表面低档 `r.DreamSurface.Quality 0` 始终跳过两张图的更新。
专用服务器不运行植物计算着色器。

在 **DDW 面板 ▸ 地面和水 ▸ 交互植物** 调整恢复时间、低草按压范围和高株让开范围。
展开高级设置可分别调径向冲力、水波和拨雾强度，指定地面高度，并设置两层的回弹频率和阻尼。
这些是项目设置。只要样地还在，关掉面板上的常驻开关也会按需更新。要临时只看风，可以用 `r.DreamSurface.Plants 0`。

## 每次接触只报一次

* 把 **Dream Surface Interaction** 挂到脚或车轮上。组件负责[脚印](interaction.md)，停步时仍会让植物
  分开，不重复触发脚步声、水花或踢叶。
* C++ 调用 `ReportStep`，依次传世界位置（cm）、速度（cm/s）、半径（cm）、力度（0–1）、是否影响雪和沙尘、
  是否搅动水洼、是否为车轮。最后一项默认关闭。原来的 `Stamp` 也会以零速度传给植物，同一步选一个入口即可。
* 批量输入沿用[接口](../world/interface.md)的 `PushDisturbances`。焦点 51.2 m 内的输入按距离从近到远处理。
  地面印记与植物接触每帧各有 256 个名额，地面收满后植物仍可接收。速度决定推开方向，车轮沿行进方向向后覆盖一段。
* 要保持身体占用的空间，每帧为每一段调用一次 `PushPlantCapsule`。两端球心用世界坐标（cm）。
  只有第一端是当前地面的落脚点时才启用 `bGrounded`。持续的胶囊不会新增印记或触发 `OnPlantStep`。
  倒地时可沿四肢和躯干各放一段。

```cpp
#include "DreamSurfaceSubsystem.h"

void ApplyFoot(UDreamSurfaceSubsystem& Surface, FVector Sole, FVector Knee, FVector Velocity, bool bLanded)
{
    if (bLanded)
    {
        Surface.ReportStep(Sole, Velocity, 15.f, 1.f, true, true);
    }
    else
    {
        Surface.PushPlantCapsule(Sole, Knee, Velocity, 15.f, 1.f, true);
    }
}
```

## 接入自己的模型

打开 `/DreamDynamicWorld/Surface/M_DreamPlant` 查看连线。材质函数在 **Dream Dynamic World ▸ Plants**
下，路径为 `/DreamDynamicWorld/Surface/MF_DreamPlantMotion`。根与顶点都用变形前的绝对世界坐标。

| 函数输入 | 接法 |
| --- | --- |
| `RootWS` | 单株把根部枢轴从 **Instance** 变换到 **World**。一个组件里可能有成千株植物，各株需要独立的根。 |
| `VertexWS`、`NormalWS` | 材质偏移前的顶点世界位置与世界空间顶点法线。 |
| `Height` | 实例缩放后的株高（cm）。分别变换根和沿局部 Z 轴向上一个株高的点，取两点间距。 |
| `Tall`、`Press` | 草用 0、0。蕨用 0、0.92，受压时叶片向外铺开。芦苇和灌木用 1、0。 |
| `Response`、`MaxDegrees` | 弯曲倍率、最大弯角，默认 1 和 86°。示例灌木的倍率为 0.74。 |
| `Flutter`、`Bands` | 叶尖细节、弯角分档数。分档数为 0 时连续弯曲，与卡通配色独立。 |

将 `Offset` 接到 **World Position Offset**。`BentNormalWS` 经 **Vertex Interpolator** 插值后归一化，
接到 **Normal**，关闭 **Tangent Space Normal**。函数一起旋转根到顶点的向量和法线。叶尖比根部滞后，
还会读取所在位置的变化。植物倒伏后受风减弱。材质的 **Max World Position Offset Displacement**
要能容纳缩放后最高叶尖的位移。超出限制时位移会被截断。示例父材质预留 260 cm，样地缩放不超过 1 时草和蕨使用的
`MI_DreamPlantLow` 预留 108 cm。

一簇多株时，在 **UV1** 存每株根部的局部 X、Y（cm），同一株的所有顶点写相同的值，根部局部 Z 为 0。
将 `ClusterRoots` 设为 1。生成光照贴图时保留 UV1，关闭 Nanite 对这些坐标的 UV 插值。
没有逐株根数据时保持 `ClusterRoots = 0`，将 `PlantHeight` 设为模型原高，整簇共用实例枢轴。
示例模型使用顶点色，局部 Z 朝上，草、蕨、芦苇、灌木的原高依次为 40、54、120、78 cm。

## 调动作

高低两套欠阻尼弹簧在同一次计算中更新。低草保留倒向，反着走过时会抵抗突然翻向，然后逐渐恢复。
高株绕人让开，离开后越过平衡点再回摆。同一格里，两张图分别保留当帧最强的一次接触。
**Plant Recovery** 是低草倒伏的衰减时间常数，默认 3.5 真实秒。低株与高株的默认角频率分别为
21 和 8.6 rad/s，阻尼比分别是 0.345 和 0.224。**Plant Press Reach** 和 **Plant Part Reach**
分别给按倒与让开增加 15、36 cm 的作用距离。

* 风场爆发会沿径向推开植物。把 **Plant Blast Response** 设为 0 即可单看风的影响。
* 一步最多踢起 8 片落叶，单块样地最多同时模拟 48 片在空中的叶子。叶子最终落回平面。
  **Litter Count** 设为 0 可去掉落叶。
* **Plant Wave Response** 根据[足迹图](interaction.md)中的波面斜率带动近处的根。
  需要表面图、液态水和涟漪。力度为 0 的水洼印记能单独激起水波，便于排除直接踩压。干地和完全冻结的水面不会带动植物。
* **Plant Mist Response** 让最近四个脚步在贴地薄雾里短暂推开空隙。低处积存的浓雾保持原样。
  三种响应都能独立调到 0。

## 范围和限制

围绕焦点覆盖 64 m 见方，每格 12.5 cm，共 512 × 512 格。移动时保留重叠区域，清空新露出的边条，
跳出整幅范围会丢弃历史。两张 RGBA16F 贴图 `RT_DreamPlantLow`、`RT_DreamPlantTall` 各为
512 × 1,024，上半幅 RG 存 XY 弯角（弧度），BA 存角速度（rad/s）。下半幅保存同一世界位置的上一帧姿态，
供 **Previous Frame Switch** 使用。贴图合计 8 MiB，持久状态缓冲另占 6 MiB，其中倒伏量为全精度。
加密植被时，可用 **Velocity** 缓冲检查 WPO 速度，另测阴影开销。

同一时刻只有一个高度层，默认跟随焦点下方的地面。高架地面可关闭 **Follow Plant Ground**，再填
**Plant Ground Z**。**Plant Height Range** 默认 75 cm。超出高度层或范围的根在 WPO 距离内只受解析风影响。
桥面和桥下同一 XY 不能各自保留踩痕。植物图只影响本地画面，不联网同步，也不会改变玩法采样。

仓内附带现成资产。重新生成的顺序见[安装与生成](../getting-started/setup.md)。
