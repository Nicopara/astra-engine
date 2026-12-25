---
type: Finding
title: Astra.UI media queries - orientation, height, aspect ratio, and, lists
description: How @media works in Astra.UI, how a resize switches styles, what changed for existing sheets, and what isn't supported.
tags: [astra_ui, css]
status: stable
sources:
  - id: native
    title: Native doctests modules/astra_ui/tests/test_astra_ui_css.h, 2026-12-25. 10 new cases failed on the old parser (50 of 60 passed) and pass now; 1 more covers AstraUIRoot in a resized SubViewport. 2 more from the review failed first. 63 of 63 [AstraUI] cases pass. Full suite 1630 of 1630, headless Linux build.
generated: { by: claude_code/claude-opus-5-6, at: 2026-12-25T00:00:00Z }
---

The syntax is in the module README. Follows [the animation work](/project/astra-ui-animation-text-shadow.md).

# How it works

* Before, a rule kept one range of viewport widths. The parser read the first condition only and ignored what it didn't
  know, so `(orientation: portrait)` always applied.
* Now the stylesheet keeps each `@media` block with its list of queries and the index of the block around it. Rules,
  `@keyframes`, variables and font faces hold the index of their block.
* The blocks are evaluated when the sheet is parsed and when the viewport size changes. Matching a rule only looks up
  the result. Nesting through the index also avoids multiplying out nested lists.
* A resize already restyled every panel; now it evaluates the blocks first. `AstraUIRoot` passes on its viewport's size
  every frame, so a rotation shows in the next one.
* Aspect ratios are compared by multiplying out, so 1920 x 1080 is exactly `16/9`.

# Changes for existing sheets

* `:root` variables and `@font-face` inside `@media` used to apply always. They now follow the condition.
* A query that isn't understood used to apply always, such as `print` or `(min-width: 40em)`. It now never applies.
* With several conditions, all count. Before, only the first did.
* A `background-image` stayed on the panel after its rule stopped applying, also with `:hover`. It now goes away, and a
  texture set by code comes back.
* `background-image: none` used to be ignored, so a query couldn't remove an image. It now removes the image of a
  weaker rule. A sheet that already has such a line changes look: check those screens.
* `(a)and (b)` is accepted, as minifiers write it. `(a)and(b)` is not, as in CSS.

# Not supported

`not`, `or`, the range syntax (`width >= 600px`), exact `width`, `height` and `aspect-ratio`, and lengths other than
`px`. Queries with these never apply.
