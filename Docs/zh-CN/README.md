# DreamDynamicWorld 文档

[English](../README.md) · [简体中文](README.md)

英文 Markdown 是维护的原文，这里是它的中文翻译。可以直接在仓库里看，也可以看文档站
<https://world.toolchain.64hz.cn>。中文合并进插件后随站点一起发布。

## 目录

- [概览](index.md)、[安装与设置](getting-started/setup.md)
- [世界时钟](world/clock.md)、[室内、房间与门窗](world/interiors.md)、[从别的代码使用](world/interface.md)
- [天空](sky/index.md)：[云](sky/clouds.md)、[云体积](sky/cloud-volumes.md)、[夜空](sky/night.md)、
  [光与光学现象](sky/optics.md)、[修饰器与条件](sky/modifiers.md)、[天空时刻](sky/moments.md)；[大气](atmosphere.md)
- [天气](weather/index.md)：[雾](weather/fog.md)、[降水、沙尘与碎屑](weather/precipitation.md)、
  [风暴与手绘云量](weather/storms.md)、[温度、气候与角色](weather/climate.md)、
  [雷达与 HUD 控件](weather/radar.md)；[声音](sound.md)
- [表面](surfaces/index.md)：[材质与玻璃](surfaces/materials.md)、[遮罩、屋檐与脚印](surfaces/interaction.md)、[交互植物](surfaces/plants.md)、
  [水体](water.md)
- [风](wind/index.md)：[地形风图与风流体](wind/terrain-and-fluid.md)、[旋风](wind/whirlwinds.md)、
  [调试视图](wind/debugging.md)、[性能](wind/performance.md)
- [质量档位](quality.md)、[Sequencer 与离线渲染](sequencer.md)
- [编辑器工具](tools/editor.md)、[展示关卡与测试关卡](tools/showcase.md)、[控制台命令](tools/console.md)、
  [测试与工具](tools/tests.md)
- [架构](contributing/architecture.md)

`wind-field-research.md` 是设计风系统时的调研笔记（中文），留着是为了它的推理过程；站点不发布，也不翻译。

## 维护

- 一个主题只在它自己的页面里改，用普通 Markdown 和仓库内相对链接。每页开头的 frontmatter 写 `title` 和 `description`，站点从这里取标题和简介。
- 文档站的 `docs-sync/config.json` 把这些文件映射到固定的页面 ID：挪动文件要在那里改映射，公开网址不变。本页是仓库导航，站点不发布，手工翻译。
- `zh-CN/` 与英文路径一一对应。旁边的 `zh-CN/.align/` 记着每段中文是从哪段英文翻来的，英文改了只重翻改过的段落。翻译不对就直接改中文页，下次运行会保留。
- 翻译用 [dreamdocs](https://github.com/TypeDreamMoon/dreamdocs) 生成和检查：`dreamdocs status` 列出过期和缺失的段落，`dreamdocs translate --plugin .` 翻译它们，CI 跑的是 `dreamdocs check --plugin .`。本插件的设置在 `dreamdocs.json`，术语表和给译者的说明在 `zh-CN/.dreamdocs/`。`main` 上的文档改动后，CI 会翻译过期的段落并开一个 PR。`sky/cloud-volumes.md` 原本用中文写成，现在以英文为原文。
