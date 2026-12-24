---
type: Finding
title: Astra.UI keyframe animations and text-shadow
description: How @keyframes/animation and text-shadow work in Astra.UI, what they cost, and what they don't cover.
tags: [astra_ui, css, abi, animation, fonts]
status: stable
sources:
  - id: native
    title: Native doctests modules/astra_ui/tests/test_astra_ui_css.h, 2026-12-24. 2 text-shadow and 8 animation cases failed before their implementation. The review fixes added 9 cases, 6 of them seen failing first; the other 3 cover behaviour that already worked. 35 of 35 [AstraUI] cases pass. Full suite 1602 of 1602. Runtime ABI audit on the Linux editor build: 260 of 260 exports, 0 failures, astra_ui at version 3. Managed layout probe: 73 structs, 0 failures.
  - id: gpu
    title: Captures of one scene at 5 times on a Radeon RX 6800 (RADV, Vulkan, Forward+, 760 x 480, fixed 20 fps steps), 2026-12-24. For the review fixes, before and after captures of half-transparent shadowed text with and without glass, on Forward+ and Compatibility.
  - id: bench
    title: Benchmark of 500 panels, 400 of them labels, median of 300 steps (60 for shadow repaints) in a headless editor build, one run after the fixes; GPU times on the same card with 400 labels, one run per size.
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-24T00:00:00Z }
---

Follows [the CSS parity work](/project/astra-ui-css-parity.md). The syntax is in the module README.

# text-shadow

* The list is part of `AstraUIStyle` (`text_shadow_*`, 8 entries at the end), so struct-styled panels can use it and
  `astra_ui_panel_get_computed_style` reports it. The struct grew from 392 to 620 bytes; the ABI version is 3. Flat
  arrays, because a new struct in an ABI header needs its own layout guard and manifest entry.
* Blur 0 is one more text draw per shadow. A blur is 5 draws: outlines at 1, 3/4, 1/2 and 1/4 of the blur radius and
  the glyph, with opacities that add up to roughly a gaussian falloff. Godot's outline size is 4 times the radius in
  pixels (`FT_Stroker_Set` in `text_server_adv`). At a 12 px blur faint steps are visible at 2x zoom.
* Fonts with a fixed size (bitmap) have no outlines and get rings of 8 copies. Not tested on a screen, and neither
  are MSDF fonts, whose shader limits the outline to the font's pixel range.
* A shadow without a color has a stored alpha below 0, which stands for the text color. The renderer looks it up when it
  draws, so an inherited shadow follows the inheriting panel's color, as `currentcolor` does.
* Below full opacity, shadows and text go into a canvas group that applies the opacity once. Before, each was faded by
  itself and the outline showed through the letters. On Forward+ the result is within 1 of 255 of the exact half. On
  Compatibility, soft edges are up to 48 of 255 off and blurs look weaker; the cause wasn't looked into.
* The group clears the whole back buffer: 400 outlined labels at opacity 0.5 take 1.6 ms of GPU time at 760 x 480 and
  8.1 ms at 1920 x 1080, against 0.04 and 0.07 ms at full opacity, which uses no group.
* Panels with their own material, or inside a content warp, are still faded per draw: groups can't be nested.

# Canvas groups and screen textures

The renderer copies the screen once per canvas, for the first item that reads it, into the same buffer that canvas groups
are composed in. Any reader after a group would see the group's leftovers. So once a text group has been used, each
glass panel, panel with a material and the water cursor gets a copy of its own right before it
(`update_screen_copy`). Copying after the group instead doesn't work: the renderer then takes the screen as read, and
glass misses what was drawn since. Two results:

* Glass on top of other glass then blurs it too. Without text groups it shows only what was there at the first copy.
* Other canvas items in the same canvas that read the screen after the UI aren't covered, as with Godot's `CanvasGroup`.

# Animations

* State is in `AstraUIPanel::animation`, allocated only for panels whose `animation-name` has keyframes. Other panels
  pay two null checks per frame.
* Each frame the panel's own values are put back before rules, inheritance and transitions run, and the animated ones
  go on top afterwards. So a transition never starts from an animated value, and children inherit the animated color.
* A frame marks paint or layout dirty only if a value changed. A finished animation redraws nothing, also with
  `forwards`, and neither does one on a panel that isn't displayed, itself or through a parent. An endless animation in
  a hidden parent costs 17 us per frame with 500 other panels, 66 us when visible and about 16 us with none at all.
* It starts again when its panel is displayed or attached again, as in CSS.
* Sizes in different units are mixed in pixels, with percentages of the parent's inside as of the last layout. A 0 takes
  the other side's unit. `auto`, and percentages of a parent whose height is `auto` or that is a grid, switch halfway.
* `transform: scale(0)` draws nothing and takes no pointer, children included. Scales up to 0.01 used to be drawn as 1.
* Found on the way: a change of a panel's opacity didn't repaint its children, which kept the old one. The renderer
  now compares the combined opacity. This also corrects opacity transitions.

# Still different from CSS

* No lists of animations, `cubic-bezier()`, `steps()`, `animation-play-state` or timing function per keyframe.
  A declaration with any of these in the shorthand is ignored as a whole.
* `transform` takes one function, and moves or scales only the panel's own box: not its children, and scale doesn't
  change the size of its text. This holds for animations as it did for transitions.
* Colors are mixed without premultiplying, so a fade from `transparent` passes through grey. Transitions do the same.
* Animating `background-color` on a panel with a gradient changes only the gradient's first color.
* `box-shadow` still doesn't parse a color with spaces in it, such as `rgba(0, 0, 0, 0.5)`; `text-shadow` does.

# Testing notes

* `TESTS_ENABLED` is only defined for modules that ask for it in their `SCsub`; without that, test-only code in a
  module is silently left out and the link fails.
* `--first` and `--last` of doctest have no effect through `--test`: four "shards" each ran the whole suite. One run
  takes about 10 s, so it needs no sharding.
