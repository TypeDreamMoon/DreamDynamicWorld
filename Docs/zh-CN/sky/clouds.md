---
title: 天空云
description: 天空云渲染器、它的三种外观、云场与色调、漏斗云和平面云。
---

模块 `DreamSky`。每个天空上的积云都由天空云渲染器绘制；在关卡中手动放置的小云是[云体积](cloud-volumes.md)。

<a id="the-cloud-renderer"></a>

## 云渲染器

云由插件自己的云渲染器绘制（`Source/DreamSky/Private/DreamSkyCloudRenderer.*`、`Shaders/Private/DreamSkyCloudRender.usf`）：对每个视图，在 base pass 之后紧接着有一个计算通道，以降低的分辨率（`DreamSky.CloudRender.Downsample`，2）用共享的云步进（`DreamCloudMarch.ush`）步进云场——按积雨云对该层的距离界限跳过晴空，在表面附近一步不超过一个絮团的距离（对 toon 表面只按距离，对积云则走到覆盖五分之一为止，无论该层还剩多少：拉伸到剩余的采样数，细薄的边缘落在步与步之间，排成一行行虚线），每条光线的步进按像素和帧错开——第二个通道混合之前的帧，这些帧按云的深度以及这期间风的漂移重新投影（`DreamSky.CloudRender.History`，0.9；自那时起世界时钟走得越远，混合得越少，`1 / (1 + game seconds / 60)`：实时下全部混合，日速越快混合越少，跨越跳跃时完全不混合；在世界电影模式下、Movie Render Queue 渲染时，以及序列驱动时钟时（其时间轨：二十秒六小时）完全不混合：每一帧都以全分辨率单独绘制，采样数加倍，且没有逐像素抖动，`DreamSky.CloudRender.Cinematic`，1），云被铺在场景之后的天空像素之上，并处于天空的高度雾之下，正如引擎给自己的云加雾那样；它们会接收穹顶的天气雾霾和闪电。三种外观（`ADreamSky.CloudLook`，或控制台的 `DreamSky.CloudRender.Look`）：**toon**（表面，按其法线以及朝光的阴影受光一次，并以风格的少数色调绘制）、**realistic**（密度按散射受光：柔和）和 **painted**（密度按透过它的光以风格的受光、半明和阴影色调绘制：硬边、不透明，靠近太阳处带银边，就像动画背景中的云）。写实外观的每个采样，光穿过空气到达它的方式与大气透过率表所述一致（DreamAtmosphere，与构成天空的是同一种空气），前提是该表已构建；在此之前使用相同系数的解析空气（`DreamSky.CloudRender.Atmosphere 0` 遵循这一点）。云与云之间的空气就是穹顶自己的天空（`DSky_SkyBackdrop`：经过风格调色的物理天空，其渐变如 `GradientBlend` 所述）。toon 云和 painted 云的受光色与阴影色同样来自物理天空的光：受光色调取大气之外的太阳光和月亮光穿过空气到达云底的部分，阴影取天空的环境光（即天空算出的 `DDW_AmbientSky` / `Equator`）——默认在每个时刻都保持与风格的 `CloudLitColor` / `CloudShadowColor` 一样亮，其颜色即光的颜色（`bCloudMatchStyleBrightness`），因此低角度的太阳会自行把云染红——它们的色相随太阳高度角按 `CloudLitToStyle` / `CloudShadeToStyle`（手绘外观为 `PaintedCloudLitToStyle` / `PaintedCloudShadeToStyle`）所述朝风格自身的颜色偏移，亮度保持不变：正午不偏移；太阳下落时，阴影回到风格的蓝紫色（暖光的补色），受光面则褪去一部分落日的饱和度（手绘外观更多），但仍随光一起变暖；夜间为风格的月光灰蓝色，无论夜间光是什么色相——然后乘以风格的 `CloudLitScale` / `CloudShadeScale` 曲线（白色；`PaintedCloudLitScale` / `PaintedCloudShadeScale`）；`bCloudColorsAbsolute` 则按原样使用风格的曲线。写实外观和手绘外观从风格中取得设置（`RealisticClouds`、`PaintedClouds`，以及 `CloudShadowReach`，即它们朝光方向的着色延伸多远），关卡上的云覆盖设置优先于它们；在 Actor 上，`CloudSunScattering`（2.5）增强其中太阳和月亮的散射（它们的多重散射会损失光：为 1 时受光的积云会呈浅灰色），`CloudShadowTracingDistance`（6 km）是每个采样朝太阳方向看多远。一张围绕视图的朝太阳方向的光学深度图给它们着色，并把它们的影子投到地面上（天空施加在其太阳上的光照函数，`M_DreamCloudShadow`）：在每种外观下，它们都会把阳光从地面完全遮去；风格的 `StylizedCloudShadow` 会在 toon 云和 painted 云下降低碎云之间的这一值（比如 0.55：手绘背景的云影显得轻盈而温暖），随着云量增大上升到全部（阴天不投射太阳阴影）；`GroundShadow` 覆盖项可为任何外观设置它。一张它们的全景图（`RT_DreamCloudPanorama`，512 × 128，覆盖上半球以及地平线下方一点——云是从下方看到的——每纹素约 0.7°；每四帧更新其一半行，每八帧更新全部，代价与一整张 256 × 128 的全景图相同）就是穹顶在天空光捕获中显示的内容，因此天空光和反射能看到它们：静止的池塘会倒映出积云，而不是一块块的方块。从层底上方看时，视图与地面之间的云同样会被绘制在场景之上，就在后处理之前：在那里它们会遮住挡在它们前面的任何半透明物体（雨、粒子、玻璃）。它不会在从层下方看到的更近景物之前绘制云，也不会绘制飞入云中的视图（云体积用于近处的云）。穹顶位于 1000 km 之外（`DomeRadius`），超出任何地形。`DreamSky.CloudRender.Debug 1` 显示云进入天空像素的位置，`2` 显示未找到云的光线，`3` 显示每条光线如何取用之前的帧（绿色为其历史，黄色为本帧没有，红色为其历史在屏幕外，蓝色为仅本帧），`4` 把步进的逐像素抖动固定住；`DreamSky.CloudRender.GroundShadowReference <steps>` 以每纹素一次均匀步进算出地面阴影，作为太阳贴图的地面贴图的参照。太阳贴图（围绕视图的朝太阳方向的光学深度，分近、远两级级联）每帧重绘一个切片，两级级联轮流进行（`DreamSky.CloudRender.SunMapSlices`，6：每十二帧各自完整重绘一遍；为 1 时每帧重绘一整级级联），当视图移动一个纹素或光源转过四分之一度时（在该级级联轮到时）整张重绘，时钟跳跃时立即重绘，电影模式下每帧重绘。在展示关卡 1280×720 的多云视图下（光线为半分辨率），云耗时约 0.83 ms（toon）和 0.97 ms（写实）（其中步进占 0.68 和 0.82，一个太阳贴图切片占 0.08），`ProfileGPU`，在 RTX 4070 Ti SUPER 上。

<a id="light-and-motion-in-realistic-clouds"></a>

### 写实云的光照与运动

天空风格的 `RealisticClouds` 下有两项设置，范围都是 0 到 1。对比时先固定镜头、暂停世界时钟，每次只改一项。

- **`DiffuseRelief`**（默认 0.85）让云团间的凹陷处更暗。向外凸起的部分能接到天空光和附近亮云反射的少量光线。暴雨时抬头看，能分辨低垂的云底起伏和下方薄雾里的阴影。这一项只调光照，云的密度保持不变。
- **`BillowMotion`**（默认 0.75）让云顶比云底沿风向多移动一些。恢复时钟后，可以看到云团翻卷、抬升。开启 `CloudDetail` 时，近处的云边还会顺风拉出细丝。这层细节在 3 到 15 km 之间逐渐淡出。设为 0 会恢复原来的侵蚀纹理，整团云仍能随风漂移。

预览时可分别用 `DreamSky.CloudRender.Relief` 和 `DreamSky.CloudRender.Motion` 覆盖这两项，试试 0 和 1 的差别。设为 `-1` 就会重新跟随风格。两项设置用于天空中的写实云。如果需要单独摆放一团能挖洞的云，见[云体积](cloud-volumes.md)。

<a id="inspect-a-cloud"></a>

### 检查云层

请在主视图中用透视投影检查云层，等可见云层完全切换到 **Realistic**（写实）再看。云层单独指定的外观可能优先于 `DreamSky.CloudRender.Look 1`。检查画面不会进入场景捕获、反射或用于照明的全景图。

可以对准逆光的云边，逐行执行下面的命令。左半边显示检查结果，右半边保留完整渲染。

```text
DreamSky.CloudRender.Look 1
DreamSky.CloudRender.Compare 0.5
DreamSky.CloudRender.Inspect 4
```

| `DreamSky.CloudRender.Inspect` | 左侧画面 |
| --- | --- |
| 1 | 直射光的单次散射 |
| 2 | 太阳可见度。越亮的地方，透过的直射光越多 |
| 3 | 沿剩余视线看到的密度。密度由低到高，颜色从蓝色经过青色变到橙色 |
| 4 | 只关闭 `DiffuseRelief`，两侧保留相同的运动 |

模式 1–3 显示叠加雨幕和天气雾霾前的云层。模式 3 下，`DreamSky.CloudRender.Section 2` 会沿每条视线切掉前 2 km。把距离调到 0 至 250 km 之间，就能逐层查看云内结构。`DreamSky.CloudRender.Compare` 控制检查画面在各视图中所占的比例，范围为 0 到 1。

用 `DreamSky.CloudRender.Inspect 0` 关闭对比。要重置上面用到的所有预览设置，逐行执行下面的命令。

```text
DreamSky.CloudRender.Inspect 0
DreamSky.CloudRender.Compare 0.5
DreamSky.CloudRender.Section 0
DreamSky.CloudRender.Relief -1
DreamSky.CloudRender.Motion -1
DreamSky.CloudRender.Look -1
```

<a id="where-the-clouds-edges-stray-to"></a>

### 云的边缘偏离多远

云里的每个点读天气图时，都会从自己的位置偏开一点，偏开的方向和距离随位置和高度缓慢变化。这样，天气区和手绘云的边缘在云里会参差不齐，不会照着画的形状来。`CloudEdgeWander`（km，默认 1）是每个方向最多偏离多远。不管它设成多大、`CloudScale` 是多少，偏移的变化都比位置本身慢，所以边缘不会折成钩子和圆环。设为 0 时，边缘正好在画的位置上，会露出直壁；**这不是加这个设置以前的样子**，没有哪个值能恢复以前的效果。从约 1.5 起，边缘可能伸出尖角；值越大，阵雨的云也可能离它的雨越远。

加这个设置以前手绘的小云，现在会**变小**：实测 400 处小云，每处都用半径 1.2 km、强度 0.8 的笔刷点一下，云的总面积比以前少 39%；勾上 *Convective* 画的少 45%。想要云更大，就用更大的笔刷半径，或者多画几笔重新画。

<a id="the-steep-edge-of-a-sheet"></a>

### 云层的陡边

从晴空到合拢的云层，云量会经过中间的每一种云，其中就有浓积云。如果浅色云层在两三公里内就合拢，比如手绘云带的边，浓积云就会在云层外围立成一圈墙，大约有云层的两倍高。`CloudSheetEdge`（默认 1，范围 0 到 1）让那里的云和云层一样低；设为 0 时墙会立起来。它会找云量变化很陡的地方，再看往里 1.5 km 处有没有合拢的云层。是否合拢和云层自己的判断一样，也要看周围一带的云量，所以阵雨和小云的云塔不受影响。风暴变暗的云层也会保留云塔。又宽又缓的边不受影响，所以大片浅色天气区边缘的云会比中间的高一些。

<a id="shower-towers"></a>

### 阵雨的云塔

晴空里飘过的阵雨（本地云量比周围一带高出不少），会长成一群积云。`CloudShowerTowers`（默认 1，即默认开启；范围 0 到 1）让它变成一群高低不同的云塔：云形随高度变化慢到原来的三分之一，每个云团从底到顶连成一体；塔顶按云团的强弱，从本类云高度的一半左右到稍高于全高。设为 0 时，云团会一路合在一起，成为一个和阵雨区形状一样的圆包。它只作用于本地云量比周围高出约 0.2 以上的地方；均匀的天气、云层、合拢的云和风暴都不受影响。`DreamSky.ShowerTowers` 可以强制设定。

<a id="the-cloud-field"></a>

## 云场

该场（`Shaders/Private/DreamSkyCloudShape.ush`，来自 Setup 生成的 3D 噪声 `T_DreamCloudNoise`）的构建方式与 UDS 的体积云相同。天气图的覆盖率在每个点挑选云的类型：小的晴天积云、高耸积云、层积云、阴天云层。低频的 Worley 单元构造在随覆盖率上升而下降的阈值处切割，决定云可以出现在哪里——各种尺寸的完整云朵，有的地方密集、有的地方稀疏——而该类型的垂直剖面随高度使其收窄：小积云只停留在云底之上最低的几百米（`CloudLayerHeight`，0.6 km），高耸积云攀升至 4 km 层并逐渐收窄、向下风向倾斜，阴天云层将其填满、云底在这里那里被抬高；正在破裂的阴天沿参差游走的线条裂开。翻滚侵蚀它（`CloudErosion`；只做侵蚀，从不增加云）——Worley 隆起聚集成各种尺寸的团块，而非大小相同的球体——在小云上最多，在阴天云层的底面几乎没有，而更精细的倍频使靠近视点处的边缘磨损（`CloudDetail`）。云在漂移时生成与消散（`CloudFormationSpeed`：为 1 时一朵云在约 20 个游戏分钟内形成并消散，为 0 时保持每个形状），遵循世界时钟，因此某一时刻总是显示相同的云。晴天积云随时辰变化（`CloudDiurnal`）：早晨较少且扁平，到午后堆积成高积云，临近傍晚下沉并破碎。太阳下沉时被压低的积云，是由上下对不齐的云形切片拼起来的，顶和底错开，也比白天的更碎；`CloudEveningCoherence`（默认 1，即默认开启；范围 0 到 1）让每朵从底到顶连成一体（云形随高度变化慢到原来的三分之一），也不比白天的更碎。上午、正午和太阳高于 `CloudEveningFrom` 时它不起作用；12 点到 14 点渐入，20 点到午夜渐出。`DreamSky.EveningCoherence` 可以强制设定。在风暴的黑暗之下，最强的单体从云层中攀升为积雨云，最高达 10 km，并在那里铺展成砧状，而风暴的底部低垂成破碎的卷状，下方有参差的碎云；远处的风暴下方挂着灰色帘幕般的雨。`CloudTowerBillow`（默认 1，即默认开启；范围 0 到 1）让积雨云的塔身堆起随高度变化的小塔，分层鼓包浅到原来的三分之一；设为 0 时塔身是几层很深的鼓包，竖纹从底贯到顶，远看像光滑的花瓶。只有风暴的云塔会变。`DreamSky.TowerBillow` 可以强制设定。`CloudDeckRelief`（默认 1，即默认开启；范围 0 到 1）让层积云顶起伏成两种尺度：约 7 km 宽的大穹顶上，云团更高、整个云顶高出约 300 m，穹顶之间的云顶保持原高（只抬不压，所以从地面仰看阴天不会变亮）；设为 0 时云团都一样大，从上面看像一片雪地。云底、雨层和风暴不受影响。`DreamSky.DeckRelief` 可以强制设定。两者之间的空气以它们身后天空自身的颜色遮蔽远处的云，越低越浓（`CloudVisibility`、`CloudHazeHeight`）：塔状云的底部沉入地平线，而其顶部依然清晰。在这一切之上是沿风向的纤细卷云条（`CloudHighCover`、`CloudHighAltitude`）。卡通云呈现周围天空的颜色（`CloudSkyTint`：日落时低处偏暖，头顶深蓝），并在太阳旁边捕捉其光辉。太阳较低时，其光晕沿地平线铺展。当天光捕获穹顶时，它看不到星星，太阳圆盘只有 `SunDiskInSkyLight`，因此捕获的光没有热点。

<a id="cloud-tones"></a>

## 云的色调

卡通外观与手绘外观的色调由风格来设定，着色器中不固定任何一项。卡通外观（`ToonClouds`）：依据云团上光照从阴影经过半调再到受光调的层级——`Bands`，数量随意，每一层在何处变化、过渡多柔和、过渡到哪个色调，或以其位置上的自由 `ToneCurve` 替代——半调（`HalfToneMix`、`HalfToneTint`），底面的自有层级与最深的阴影（`UndersideBands`、`UndersideDeepTint`），云团上的光照如何计算（`KeyFacing`、`KeyUp`、`KeyHeight`、`KeyHeightPivot`、`KeyLow`、`KeyRange`），银边（`RimPower`、`RimStrength`、`RimFocus`）以及风暴使受光面暗到何种程度；其 `Advanced` 分组包含其余部分——朝向光源的云投射阴影的深度、阴影自身的光（底部、朝上、稀薄、高处）、低角度太阳的颜色、底面的辉光、云层受光的顶部、银边出现的位置、云顶保留风暴变暗的程度、云沉入天空颜色的距离，以及变薄云层中裂缝的大小与撕裂。手绘外观（`PaintedClouds`）增加了它的半调、光进入云的衰减、它的边缘、它底部的阴影以及底部保留的最低限度，并在其高级设置中增加了低角度太阳的颜色、阴影中天空的颜色、云底的主光、云层的柔和渐变、风暴的变暗以及底部下限的作用范围；天空修饰器的 *Painted Clouds* 会混合到另一组所有这些值，正如 *Toon Clouds* 对卡通外观所做的那样。默认值就是这些外观原本的样子。天空修饰器的 *Toon Clouds* 带来另一组卡通色调，并在淡入时混合过去（对渐变采样并混合）。关卡的风格覆盖会像覆盖风格的其他部分一样覆盖这一切。渲染器以自己的参数接收它们；不使用共享参数，也不使用纹理。

<a id="clouds-clearing-round-the-sun-and-the-moon"></a>

## 太阳和月亮周围云的开散

当太阳较低时，其周围的云变薄，太阳圆盘及其周围的光晕透出，月亮也是如此：每条光线上的云都从其边缘被侵蚀回去，其体积变薄，范围如 `CloudClearing.Radius`（14 度）和 `Exponent`（2，一个柔和的钟形）所规定的那样接近光源，因此云会朝光源方向收缩并淡出，而不是打开一个洞——对卡通、真实和手绘云、高云和平面云都一样（光源自身的明暗和阴影保持原样）。强度是一条关于光源仰角的曲线，`SunStrength` 和 `MoonStrength`（默认为光源较低时平缓，头顶时几乎没有）；天空修饰器的 *Cloud Clearing* 会将这四项都转向它自己的值。`DreamSky.CloudClearing <scale>` 无论风格如何设定都会对它进行缩放（0 用于对比；-1 = 采用风格的）。

<a id="funnel-clouds"></a>

## 漏斗云

龙卷风的漏斗云从云底垂下，由天空云渲染器绘制进云自身的形状中（`DSky_Funnels`），因此卡通、写实和手绘外观各自以自己的方式绘制它。在它周围，云底本身下沉（`DSky_FunnelSink`：云的形状被读取得高出那么多）——即**墙云**，横跨约三个漏斗半径，向下延伸到四分之一高度，两侧平缓倾斜、边缘略微破碎；以及风暴的**无雨底**，宽度是它的四倍，下沉得略少一些——因此墙云就是云底自身的下表面，向上融入其中，没有自己的顶部；两者都按其所在位置被平滑地变暗（墙云垂得越低越暗，在与云底相接处与周围的云底一样暗），从下表面一直向上深入云中。**漏斗云**从墙云中长出，随着龙卷风的强度向下延伸而向地面收窄（0.5 到一半，1 到地面），有自身的轮廓（取决于其尺寸：一个一路收窄的宽锥体，或一根只在底部附近变宽的绳状体），三个瓣随高度扭转并随之转动，壁上有宽大的条纹，随高空气流倾斜并略微摇摆；在顶部它向外张开，柔和地变薄融入云底，与那里的墙云一样暗。一旦触地，一圈低矮翻滚的**尘埃**就立在它的脚下。当它消亡时，它**绳化**，而不是被收回云中：到其 `Decay`（0..1）时，漏斗云仍垂到地面并变细成绳，底部宽度为原来的五分之一，且一路向下都几乎同样细，以更长的曲线摆动，并随高空气流倾斜到最多三倍远；与此同时，它的墙云、变暗的云底和尘埃逐渐消失；在约 0.8 时，绳的低处裂开一个缺口并逐渐扩大，剩下的部分变细并消失（`DSky_FunnelRope`，`DSky_FunnelBreak`）。漏斗云和它的尘埃是暗的：在风暴的阴影下呈灰色到深灰色，底部最暗，朝向光的一侧只稍微亮一点——写实外观按天空为它们照明，如同云的底部；手绘外观用其阴影色调；卡通外观用其下表面的深阴影——并且不会像远处云那样被蒙上雾（远处的漏斗云仍会被雨遮住）。任何生成旋风的对象都会向世界时钟注册它，`UDreamWorldSubsystem::SetVortex`（一个 `FDreamWorldVortex`：它在地面上的位置、底部漏斗云的半径、强度、旋转、壁速、倾斜、形成时间以及已绳化的程度；对尘卷风，`bFunnel` 为 false，尘卷风没有墙云），每帧更新它并将其移除（`RemoveVortex`）；离视野最近的四个会被绘制（`DreamSkyFunnels.h` 将它们打包进 `DDW_Funnel0..3`、`DDW_FunnelShape0..3` 和 `DDW_FunnelDecay`）。`ADreamWindVortex` 让龙卷风在其寿命的最后四分之一内绳化，随其强度下降（`FDreamVortexPlan::DecayAt`；手动放置时，用它的 `Decay`），并完整注册其墙速（漏斗云的转动据此推算，因此随强度下降的速度会让它反向转动）。漏斗云已转动了多少，从它形成时算起，按世界时钟速率下的真实秒数计算，因此时间跳跃、加载的快照或同一时刻的第二幅画面都会显示相同的结果。步进会向下到达云底以下的每个漏斗云，并在其柱体附近以及穿过其张开的顶部时采用细步长；写实和手绘外观给柱体自己的消光（无论多窄，横向约六个光学厚度）；历史权重在柱体上更小（它在数秒内就会转动和移动），在它周围的云底上则不然。`DreamWorld.Vortex Id X Y Z Radius Strength [Spin] [LeanX] [LeanY] [Speed] [Decay]` 手动注册一个（Id 0 表示新建一个），`DreamWorld.Vortex.Remove Id` 移除它；`Tools/Showcase/tour_funnel.dws`（`-Parts funnel`）展示一个漏斗云形成、触地、移走、绳化和破碎的过程。只有云渲染器会绘制它们（单靠穹顶不行）。

<a id="known-limitations-of-the-funnels"></a>

### 漏斗云的已知限制

写实外观下，从几公里外看，墙云和漏斗云的顶部是挂在云底线下的一块暗色楔形：它的顶部是被前方较亮的云底遮住的地方，而不是它自己的轮廓。写实外观下，在近处，漏斗云顶部正后方远处被照亮的云底会显出几道细的竖直条纹（穿过顶部细密台阶的光线留给更远处云的采样更少）。卡通外观下，墙云是较浅的下沉云体（从侧面照亮的卡通表面），并不比云底暗多少。手绘外观下，在近处，漏斗云张开的顶部仍会显示一道淡淡的帽檐边缘。

<a id="platforms"></a>

## 平台

渲染器需要 Shader Model 5（桌面渲染器，延迟或前向）。在移动渲染器下，以及在编辑器的移动预览中，天空绘制时不带其积云——天空本身、高云和雨幕照旧——日志和编辑器会就此提示一次。`DreamSky.CloudRender.Enable 0` 同样会略去它们：在设备配置文件中设置它，即可让某个平台没有云。

<a id="flat-clouds"></a>

## 平面云

在渲染器不绘制的地方，穹顶改为绘制平面云（`DreamSky.Clouds.Flat`，-1）：在云底处依据天气图的覆盖度和暗度绘制一张廉价的薄片——先是少量云，然后许多，然后阴天，风暴下变暗，风暴区从远处就能看见——由三层随风漂移的云噪声塑形，薄边缘处透光，中部在风格的云颜色中着色，朝向太阳的一侧更亮，远处被空气蒙上薄雾；太阳还会接受一个光照函数（`M_DreamFlatCloudShadow`），在地面上投下同样的薄片。没有任何步进：一个天空像素只需几次纹理读取。`DreamSky.Clouds.Flat 1` 用它们代替渲染器绘制（用于低质量设置或设备配置文件），`0` 则从不（渲染器不绘制的地方就没有云，和以前一样）。风格的 `FlatClouds` 设置它们的 `Opacity`、`Tones`（0 平滑；2 到 4 为平涂色调，与卡通外观一样）、`Scale` 和 `ShadowStrength`，或者关闭它们；`ADreamSky::DrawsFlatClouds` 表示它们是否被绘制。

<a id="levels-saved-with-the-older-clouds"></a>

## 用旧版云保存的关卡

天空云渲染器现在绘制每个天空的云：穹顶自带的卡通云和引擎的体积云层已移除，随之移除的还有 `ADreamSky.Clouds`、`DreamSky.Clouds`、`VolumetricCloudMaterial`、`DreamSky.CloudMaterial`、`VolumetricLayerThickness`、`VolumetricTracingDistance`、`VolumetricSampleCountScale`、`VolumetricBaseSkyOcclusion`、`VolumetricShadowResolution`、`VolumetricShadowSamples`、`bVolumetricHalfResTracing`、`VolumetricClouds` 和 `CloudsBelow` 组件、`M_DreamVolumetricCloud`、`M_DreamVolumetricCloud_Painted` 和 `M_DreamSkyBelow`。之前保存的关卡在加载时会读取一次，日志中会说明这一点：卡通云变成卡通外观；体积云根据其原本使用的材质变成写实外观或手绘外观。关卡自有的材质会变成其名称所暗示的外观（如果名称中包含 "Paint"，则为手绘外观），并警告其数值未一并迁移：请在风格的 `RealisticClouds` 或 `PaintedClouds`（或关卡的云覆盖设置）中设置这些数值。手绘材质的 `EngineLight`（引擎自身光照在其色调下显现的程度）没有对应项：渲染器仅靠自身的步进来照亮手绘云。`VolumetricSunScattering` 和 `VolumetricShadowTracingDistance` 现在是 `CloudSunScattering` 和 `CloudShadowTracingDistance`，已保存的值会被读入其中；材质的 `ShadowReach` 是风格的 `CloudShadowReach`（60 km）。太阳覆盖 `CloudShadowStrength` 和风格的 `CloudShadowExposureLift` 随引擎的云一同移除：自行添加引擎云层的关卡要直接在太阳光上设置其阴影。保存一次关卡，使其以新形式保留下来。设置 `DreamSky.Clouds` 或 `DreamSky.CloudMaterial` 的控制台命令或设备配置文件不再起任何作用。
