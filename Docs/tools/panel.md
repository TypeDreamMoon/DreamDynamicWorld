---
title: Dream World Panel
description: One place for the plugin's settings, by category, with each effect on its own card.
---

The panel puts the plugin's settings in one place, by category. It does not move them: each one stays saved where it
was, and its card says where that is. **So far only the Lens category is connected**; see
[what is not connected yet](#not-connected-yet).

## Opening it

On the level editor's toolbar, choose **Dream World > Dream World Panel...**. You can also select a Dream Sky and press
*Open the Dream World Panel* near the top of its details, which opens the panel on that sky. The panel is a tab that docks
like any other. It is in the editor only.

The panel uses the editor's language: it has its own texts in English and Simplified Chinese. The names of the settings
are the engine's display names.

## What is in it

- **Search, Favourites, Modified Only and Configs** are at the top. The first three work together and cover every
  connected category, with advanced settings shown alongside the rest. Picking a category clears them.
  - *Search* looks in the names of the settings and their cards. Every word has to be found.
  - *Favourites* shows the settings with a star. The star is at the end of each row and also works when the style is
    read-only. Favourites are kept in your own editor settings, not in the project or an asset.
  - *Modified Only* shows the settings that differ from their defaults. The list is updated when you change a filter,
    undo, or switch to another style, so a row does not vanish while you are editing it.
  - *Configs* opens the [Dream World Config](editor.md#configs) menu. A config does not hold what is saved in a style.
- **Time, weather and cloud look** do the same as on the toolbar. The time also sets the level's start hour, which can
  be undone. Weather and cloud look are not saved.
- **Sky** appears only when the level has several Dream Skies. The panel starts on the one in use, and says so when you
  pick another, because changes to that one may not show.
- **Style** shows the sky's style, whether it is read-only, and whether the style or the level has unsaved changes.

Each effect has a card that says whether it is **on** or **off** in the style. That does not mean it can be seen now:
the weather, for example, may not allow it. Below that are the switch and the common settings, with the rest under
*Advanced*. These are the engine's own property rows, so undo, reset to default, copy and paste, tooltips and value
ranges work as they do in a details panel.

The lens flare has no switch of its own: it is on with any preset other than *None*. Its **Enabled** row turns it on
with the preset that style had last (*Natural* if it had none) and off with *None*. The two always agree. The last
preset is kept in your own editor settings, so a colleague may get *Natural* instead. It goes with the style when the
style is renamed, and is forgotten when the style is deleted or its file goes (another branch checked out, say) while
the panel is open: should the style come back, it gets *Natural* again.

## Where the settings are saved

Cards marked **Style** are saved in the sky's style asset (`UDreamSkyStyle`), so **every sky with that style changes as
well**. When the level overrides part of a style, the sky uses a private copy of it. The panel always edits the source
style, and the copy then follows it.

Nothing is saved automatically. Save the style and the level as usual.

### Read-only styles and copies

These cannot be edited in the panel:

| Style | Why |
| :-- | :-- |
| Anything under `/DreamDynamicWorld/` | It comes with the plugin. |
| None: the sky's *Style* is empty | The sky uses the class defaults, which every sky without a style shares. These are not the `DS_DreamSkyStylized` asset. |
| A style that is not an asset | Changes could not be saved. |

To change one, press **Make a Copy for This Level...**. This works for any style:

- Choose a name under `/Game`. If the name is taken, nothing is copied; nothing is ever overwritten.
- The copy has the same values as the source and is given to this sky. The source is not changed.
- **Undo** gives the sky its old style back. **The new asset stays**, as when you duplicate one in the Content Browser.
  Delete it there if you do not want it.
- Neither the copy nor the level is saved for you, and the panel does not ask source control for anything. Save and add
  the new asset as usual.

A copy keeps its reference to **the source's** baked sky table (`BakedSky`), as a duplicate made in the Content Browser
does. The table is used only on hardware that cannot build the sky itself, and only while the air settings still match
those it was baked from. If you change them in the copy, run `DreamSky.BakeSky <path of the copy>` to give it a table of
its own.

## While the level is being played

The panel stays on **the level being edited**, not the one being played, and says which level that is. Its settings are
locked, because changes to a style stay after playing stops. **Edit While Playing** unlocks them until playing stops; it
does not unlock a read-only style. A style cannot be copied while playing.

Time, weather and cloud look change the world being played, as they do on the toolbar. They are not saved.

## Console variables in the way

A console variable can override a card's settings, so that changing them does nothing. `DreamSky.LensGlare 0`, for
example, turns off star bursts and streaks whatever the style says. The card then shows the variable, its value and
where the value was set. **Restore** puts it back to its default, where the style decides again. That is not always `-1`:
for `DreamSky.LensFlare`, which multiplies, and `DreamSky.LensSplash` it is `1`.

Restore first takes off a value set from the console. If something else sets the variable too, such as the command line
or an ini file, Restore sets the default over it **for this session** and says what it was, since that value can come
back the next time the editor starts. If the variable cannot be restored, the panel says why. Only the variables shown
on the cards are ever changed.

## Not connected yet

The other 12 categories are listed but say *not connected yet*, and have no controls: Common, Time, Sun and Moon, Sky
and Lighting, Clouds, Weather and Particles, Fog and Light Shafts, Atmospheric Optics, Night Sky, Wind, Ground and Water,
Sound, and Quality and Performance. Edit their settings where you do now: on the Dream actors, in their assets or in the
project settings. Search does not look there.

Nor does the panel yet say why an effect that is on cannot be seen.

## Adding a setting

`DreamTuningCatalog.cpp` is the only place that says which category, card and group (common or advanced) a setting is in.
`DreamWorld.Tuning.Catalog` fails when a lens setting of the style is missing, listed twice or misspelt. It finds them by
their own categories (`Lens ...`, `Screen ...` and `Light Pillars`). It also fails when a console variable whose name
begins like theirs is on no card. Until it is sorted, a new setting of a connected effect is shown last on its card,
marked *not sorted*.

The English texts are `LOCTEXT`s in the code, and the Chinese ones are in `Tools/Localization/zh-Hans.json`. After
changing either, run `python Tools/Localization/build_locres.py`. It needs no editor, writes
`Content/Localization/DreamDynamicWorld`, and stops if a translation is missing or no longer used. `--check` only checks
that the files are up to date.
