---
type: Finding
title: Astra.UI CSS parity - state, inheritance and font-weight
description: Four places where Astra.UI differed from CSS (hover on ancestors, restyling descendants, inheritance, font-weight), what fixed them, and what still differs.
tags: [astra_ui, css, abi, fonts]
status: stable
sources:
  - id: native
    title: Native doctests modules/astra_ui/tests/test_astra_ui_css.h, 2026-12-24. 7 of the first 9 cases failed on b5488e5e2c; both font-weight cases failed before their fix, and 4 of the 5 cases added after review failed before theirs. So did 7 more for the edge cases below. 23 of 23 pass after, and the full suite passes 1590 of 1590.
  - id: gpu
    title: Before and after captures of one scene on a Radeon RX 6800 (RADV, Vulkan, Forward+, 760 x 480), 2026-12-24.
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-24T00:00:00Z }
---

# What was wrong, and the fix

* **`:hover` and `:active`** were set on the innermost panel only, so `.card:hover` went off over the card's
  own text. The root now keeps the chain of hovered and of pressed panels and diffs it on every pointer event.
  Enter and leave events still name only the innermost panel.
* **Descendants** weren't restyled on a state change, so `.btn:hover .label` never applied. The stylesheet keeps
  the parts of its rules that need a state on an ancestor; the subtree restyles only if the panel can match one. A
  first version checked only the state, so every press restyled the whole tree through the root panel.
* **Inheritance** ran only for `p`, `span`, `b`, `strong` and `em`, and read the parent in HashMap order. Styles now
  resolve parent-first, and each step a panel copies color, font size, weight and font from its parent unless it sets
  them itself. It follows a parent's color transition too.
* **`font-weight`** didn't exist, and two `@font-face` rules for one family overwrote each other, so the last one
  (often the bold face) was used for all text. See the module README for the rules now.
* **Values the parser rejected** used to leave white and 16 px, which hid that `#fff` and `1rem` weren't parsed. With
  inheritance they took the parent's value instead. `#rgb`, `#rgba`, the CSS color names, `rem` and `em` are now
  parsed, and an unknown value leaves the default again. Godot's color table has the X11 values for `gray`, `green`,
  `maroon` and `purple`; the CSS ones are its `WEB_` entries.
* **Bold without a bold face** uses an emboldened `FontVariation`. A variation around another variation ignores the
  inner one's spacing and axes, so a font that is a variation is copied and the copy emboldened. The copy is rebuilt
  when the original emits `changed`, since later edits don't reach it.
* **`inherit`, `unset` and `currentColor`** are read after `var()` is resolved. Each inherited property records where
  its value comes from (nothing, only unknown values, a value, the parent), and stronger declarations replace the
  record. Separate lists of applied and rejected properties couldn't express "a later `inherit` wins".
* **`currentColor`** in background, gradient, border and shadow colors follows the panel's text color every step. With a
  transition it eases towards the text color's target; following the eased color made it lag behind.
* **`font-size: clamp()`** once refused the whole declaration when a bound was in `vw`, `vh`, `%` or `calc()`, although
  such bounds had been ignored before and the middle value used. Viewport units and percentages now resolve every step,
  so they follow a resize; a bound that can't be parsed is ignored. Splitting at every comma also broke bounds with
  `min()` or `max()`; sizes are now parsed as nested functions, and `clamp(a, b, c)` is `max(a, min(b, c))`.
  Parsing recurses, and a review overflowed an 8 MB stack with 10000 nested `clamp()`, so more than 32 are refused. A middle value in `calc()` is still refused.
* **`font-size: 0em`** computes to zero, but text of 1 px or less is still drawn at 16 px, as before. The first version used 0 to mean "no em".
* Found on the way: a change of only the font size left Yoga's cached text size in place. It is now measured again.

# ABI

`AstraUIStyle` grew from 388 to 392 bytes (`font_weight` at the end) and the ABI version went from 1 to 2. An
engine and managed assemblies from different sides of this change refuse each other, and the UI stays off, so
games must update both. `astra_ui_panel_get_computed_style` is new: 49 exported `astra_ui_*` symbols, 48 before.

# Cost

One root of 301 panels and about 100 rules, two of them `.card:hover .label` and `.card:active .label`, headless,
mean of 50 changes, three alternating runs: a hover takes 0.040-0.047 ms and a press 0.035-0.037 ms, against 0.022-0.030 and
0.019-0.022 ms before these fixes. An idle step takes 0.006-0.007 ms, against 0.001-0.002 ms, because each step now
checks what every panel inherits.

# Still different from CSS

* A panel styled by a struct (the built-in checkbox, slider and select) doesn't inherit color, size or weight.
* Changing a panel's class, or moving it to another parent, doesn't re-match rules on its descendants.
* `inherit` and `unset` work only on `color`, `font-size`, `font-family` and `font-weight`. `bolder` and `lighter` aren't
  parsed.
* A family keeps one regular and one bold face, and the last one declared wins; a weight range counts as 400. Bold
  faces are found by the regular face's path, so two families that share a regular file share a bold one too.
* Seen in the captures, not investigated: a panel with `border-radius` draws the same background color much darker
  than one without. It was so before this change.
* `modules/astra_ui/demo` doesn't compile as shipped: GodotSharp contains Astra.UI, and the demo references the
  `Astra.UI` project as well. The GPU check used a copy without that reference.
