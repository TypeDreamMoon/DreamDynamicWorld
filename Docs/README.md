# DreamDynamicWorld documentation

[English](README.md) · [简体中文](zh-CN/README.md)

These English Markdown files are the maintained originals. Read them here or on the documentation site,
<https://world.toolchain.64hz.cn>. The Chinese translations live under `zh-CN/` and are published once they are
merged.

## Pages

- [Overview](index.md) and [setup](getting-started/setup.md)
- [World clock](world/clock.md), [indoors, rooms and portals](world/interiors.md), [using it from other code](world/interface.md)
- [Sky](sky/index.md): [clouds](sky/clouds.md), [cloud volumes](sky/cloud-volumes.md), [night sky](sky/night.md),
  [light and optics](sky/optics.md), [modifiers and conditions](sky/modifiers.md), [moments](sky/moments.md);
  [atmosphere](atmosphere.md)
- [Weather](weather/index.md): [fog](weather/fog.md), [precipitation, dust and debris](weather/precipitation.md),
  [storms and painted cloud cover](weather/storms.md), [temperature, climate and characters](weather/climate.md),
  [radar and HUD widgets](weather/radar.md); [sound](sound.md)
- [Surfaces](surfaces/index.md): [materials and glass](surfaces/materials.md),
  [masks, eaves and footprints](surfaces/interaction.md), [interactive plants](surfaces/plants.md), [water](water.md)
- [Wind](wind/index.md): [terrain map and fluid](wind/terrain-and-fluid.md), [whirlwinds](wind/whirlwinds.md),
  [debug views](wind/debugging.md), [performance](wind/performance.md)
- [Quality levels](quality.md), [Sequencer and offline renders](sequencer.md)
- [Editor tools](tools/editor.md), [the Dream World Panel](tools/panel.md),
  [showcase and test levels](tools/showcase.md), [console commands](tools/console.md),
  [tests and tools](tools/tests.md)
- [Architecture](contributing/architecture.md)

`wind-field-research.md` is the research note (in Chinese) the wind was designed from; it is kept for its reasoning,
is not published on the site and is not translated.

## Maintenance

- Edit one topic in its own page, in ordinary Markdown with repository-relative links. Each page starts with a
  `title` and a `description` in its frontmatter; the site takes both from there.
- The documentation site's `docs-sync/config.json` maps these files to stable page IDs: moving a file needs a mapping
  update there, not a new public URL. This index is repository navigation only: the site leaves it out and it is
  translated by hand.
- `zh-CN/` mirrors the English paths. Beside it, `zh-CN/.align/` records which English paragraph each Chinese
  paragraph was translated from, so when the English changes only the changed paragraphs are translated again.
  Correct a translation by editing the Chinese page directly; the next run keeps the edit.
- Translations are made and checked with [dreamdocs](https://github.com/TypeDreamMoon/dreamdocs): `dreamdocs status`
  lists the stale and missing paragraphs, `dreamdocs translate --plugin .` translates them, and
  `dreamdocs check --plugin .` is what CI runs. Its settings for this plugin are in `dreamdocs.json`, the glossary and
  the translator's instructions in `zh-CN/.dreamdocs/`. After the manuals change on `main`, CI translates what is stale
  and opens one pull request with it.
