---
type: Finding
title: Astra.UI keyframe animations and text-shadow
description: How @keyframes/animation and text-shadow work in Astra.UI, what they cost, and what they don't cover.
tags: [astra_ui, css, abi, animation, fonts]
status: stable
sources:
  - id: native
    title: Native doctests modules/astra_ui/tests/test_astra_ui_css.h, 2026-12-24. 2 text-shadow and 8 animation cases failed before their implementation; 26 of 26 [AstraUI] cases pass with the parity work merged in. Full suite 1593 of 1593. Runtime ABI audit on the Linux editor build: 260 of 260 exports, 0 failures, astra_ui at version 3. Managed layout probe: 73 structs, 0 failures.
  - id: gpu
    title: Captures of one scene at 5 times on a Radeon RX 6800 (RADV, Vulkan, Forward+, 760 x 480, fixed 20 fps steps), 2026-12-24.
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

# Animations

* State is in `AstraUIPanel::animation`, allocated only for panels whose `animation-name` has keyframes. Other panels
  pay two null checks per frame.
* Each frame the panel's own values are put back before rules, inheritance and transitions run, and the animated ones
  go on top afterwards. So a transition never starts from an animated value, and children inherit the animated color.
* A frame marks paint or layout dirty only if a value changed. A finished animation redraws nothing, also with
  `forwards`, and neither does one on a panel with `display: none`.
* Found on the way: a change of a panel's opacity didn't repaint its children, which kept the old one. The renderer
  now compares the combined opacity. This also corrects opacity transitions.

# Still different from CSS

* No lists of animations, `cubic-bezier()`, `steps()`, `animation-play-state` or timing function per keyframe.
  A declaration with any of these in the shorthand is ignored as a whole.
* `transform` takes one function, and moves or scales only the panel's own box: not its children, and scale doesn't
  change the size of its text. This holds for animations as it did for transitions.
* `box-shadow` still doesn't parse a color with spaces in it, such as `rgba(0, 0, 0, 0.5)`; `text-shadow` does.

# Testing notes

* `TESTS_ENABLED` is only defined for modules that ask for it in their `SCsub`; without that, test-only code in a
  module is silently left out and the link fails.
* `--first` and `--last` of doctest have no effect through `--test`: four "shards" each ran the whole suite. One run
  takes about 10 s, so it needs no sharding.
