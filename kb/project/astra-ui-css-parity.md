---
type: Finding
title: Astra.UI CSS parity - state, inheritance and font-weight
description: Four places where Astra.UI differed from CSS (hover on ancestors, restyling descendants, inheritance, font-weight), what fixed them, and what still differs.
tags: [astra_ui, css, abi, fonts]
status: stable
sources:
  - id: native
    title: Native doctests modules/astra_ui/tests/test_astra_ui_css.h, 2026-12-24. 7 of the first 9 cases failed on b5488e5e2c; both font-weight cases failed before their fix. 11 of 11 pass after, and the full suite passes 1578 of 1578.
  - id: gpu
    title: Before and after captures of one scene on a Radeon RX 6800 (RADV, Vulkan, Forward+, 760 x 480), 2026-12-24.
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-24T00:00:00Z }
---

# What was wrong, and the fix

* **`:hover` and `:active`** were set on the innermost panel only, so `.card:hover` went off over the card's
  own text. The root now keeps the chain of hovered and of pressed panels and diffs it on every pointer event.
  Enter and leave events still name only the innermost panel.
* **Descendants** weren't restyled on a state change, so `.btn:hover .label` never applied. The stylesheet records
  which states its rules need on an ancestor; only those restyle the subtree.
* **Inheritance** ran only for `p`, `span`, `b`, `strong` and `em`, and read the parent in HashMap order. Styles now
  resolve parent-first, and each step a panel copies color, font size, weight and font from its parent unless it sets
  them itself. It follows a parent's color transition too.
* **`font-weight`** didn't exist, and two `@font-face` rules for one family overwrote each other, so the last one
  (often the bold face) was used for all text. See the module README for the rules now.
* Found on the way: a change of only the font size left Yoga's cached text size in place. It is now measured again.

# ABI

`AstraUIStyle` grew from 388 to 392 bytes (`font_weight` at the end) and the ABI version went from 1 to 2. An
engine and managed assemblies from different sides of this change refuse each other, and the UI stays off, so
games must update both. `astra_ui_panel_get_computed_style` is new: 49 exported `astra_ui_*` symbols, 48 before.

# Still different from CSS

* A panel styled by a struct (the built-in checkbox, slider and select) doesn't inherit color, size or weight.
* Changing a panel's class, or moving it to another parent, doesn't re-match rules on its descendants.
* `inherit`, `bolder` and `lighter` aren't parsed.
* Seen in the captures, not investigated: a panel with `border-radius` draws the same background color much darker
  than one without. It was so before this change.
* `modules/astra_ui/demo` doesn't compile as shipped: GodotSharp contains Astra.UI, and the demo references the
  `Astra.UI` project as well. The GPU check used a copy without that reference.
