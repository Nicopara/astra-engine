# Astra.UI (`modules/astra_ui/`)

Low-latency *s&box*-style retained UI engine for **Ad Astra Engine** (`astra-engine`), combining:

1. **Native C++ Core (`modules/astra_ui/`)**
   - **Layout:** Meta Yoga v3.2.2 (`thirdparty/yoga/`) C++ Flexbox layout solver.
   - **CSS Engine (`style/astra_ui_css.*`):** Selector matching (`tag`, `.class`, `#id`, `:hover`, `:active`, `:focus`), `--var()` custom properties, `box-shadow`, `transform: translate()/scale()`, `overflow: hidden/scroll`, and smooth `transition` interpolation.
     - `:hover` and `:active` match the panel under the pointer and all its ancestors; `:focus` matches only the focused panel.
     - `color`, `font-size`, `font-family` and `font-weight` inherit from any parent except the root panel. A panel styled with a `UIStyleNative` struct sets all of these but the font family itself.
     - `font-weight` takes `normal`, `bold` or a number; `b` and `strong` are 700. From 600 up, text uses the family's bold `@font-face` (one with `font-weight: 600` or more), or an emboldened regular face if there is none.
     - Colors: `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb()`, `rgba()` and the CSS color names, and `currentColor`. `font-size` takes `px`, `rem` (16 px), `em` and `%` (of the parent's size), `vw`, `vh`, `vmin`, `vmax`, and `min()`, `max()` and `clamp()` of these, also nested. A negative size is refused, and a negative result of a function is 0. A `clamp()` bound that isn't understood, such as `calc()`, is ignored; anywhere else it refuses the declaration. So do functions nested more than 32 deep. `inherit` and `unset` on the four properties above and on `text-shadow` override weaker rules. A `color`, `font-size` or `font-family` value that isn't understood leaves the default instead of inheriting, except on `p`, `span`, `b`, `strong` and `em`.
     - `text-shadow: <x> <y> [<blur>] [<color>]` takes a comma-separated list of up to 8 (later ones are dropped), or `none`, and inherits like `color`. Without a color it uses the text color. Four shadows without blur make an outline: `-1px -1px 0 #000, 1px -1px 0 #000, -1px 1px 0 #000, 1px 1px 0 #000`. A blur is approximated with stacked glyph outlines.
       - Use few blurred shadows on text that repaints often. A blurred shadow is 5 draws of the whole text (33 with bitmap fonts), one without blur is 1. Repainting 400 labels each frame, for example to fade them in, took about 3 ms of CPU without shadows and 23 ms with 8 blurred ones. Text that doesn't change isn't repainted.
       - With an opacity below 1, shadows and text are drawn together first and faded as one, so shadows don't show through the text. Each such label costs a clear of the whole viewport: 400 outlined ones took 8 ms of GPU time at 1920 x 1080 (RX 6800), against 0.07 ms at full opacity.
       - The Compatibility renderer gives less exact faded text and weaker blurs: an opaque viewport's back buffer there is `RGB10_A2`, with only 2 bits of alpha. This is an older engine limit.
       - A panel material that reads the screen (`hint_screen_texture`) may see leftovers of a faded shadowed text drawn before it. Glass, content warps and the water cursor handle this themselves.
     - `@media` with `orientation: portrait|landscape` (a square is portrait), `min-`/`max-width` and `min-`/`max-height` in `px`, and `min-`/`max-aspect-ratio` as `16/9` or a number. Join conditions with `and`, optionally after `screen` or `all`; a comma-separated list applies if one of its queries does, and a nested `@media` also needs the ones around it. The size is that of the UI root's viewport, and styles, `:root` variables, `@keyframes` and `@font-face` inside switch when it changes, without a new stylesheet. Limits are inclusive. A query with anything else (`print`, `not`, `or`, `em` lengths, `(width >= 600px)`, unknown features) never applies.
     - `background-image: url(res://...)` or `none`, which removes the image a weaker rule set. A texture set by code is only covered by a CSS image, and `none` doesn't remove it.
     - `@keyframes` (`from`, `to`, `<n>%`, also inside `@media`) with `animation` or its longhands: name, duration, delay, timing function (`linear`, `ease`, `ease-in`, `ease-out`, `ease-in-out`), iteration count, direction and fill mode. It animates `background-color`, `border-color`, `color`, `opacity`, `transform`, `width`, `height` and their `min-`/`max-` forms; other properties in a keyframe are ignored. One animation per panel. It starts again when `animation-name` changes, and when the panel is displayed again (after `display: none` on it or a parent) or attached again; other class and style changes leave it running. A property set to `currentColor` follows an animated `color`, and keyframes can use `currentColor` too. Sizes in different units, such as `width: 0` to `100%`, animate smoothly. Between `auto` and a length, or with a percentage of a parent that is a grid or gets that size from its content, they switch halfway. If such a parent has a `min-width` in pixels, the percentage counts from that.
   - **Renderer (`render/astra_ui_renderer.*`):** Direct `RenderingServer` (`canvas_item_*` + `clip_ci` child canvas items) and Godot `Font` text rendering—zero `Control` node overhead.
   - **Host Node & Frame-Gen Isolation (`nodes/astra_ui_root.*`):** `AstraUIRoot` (`Node2D`) with automatic viewport sizing, input forwarding, `.css` file hot-reload (`set_hot_reload(true)` + `load_stylesheet("res://...")`), and `set_dedicated_hud_viewport(true)` / `get_hud_texture_rid()` for isolating the HUD into a dedicated transparent `frame_generation=false` viewport when Frame Gen is active. Works in 2D or inside a `SubViewport` for 3D diegetic UI.

2. **C# Runtime (`managed/Astra.UI.csproj`, `net10.0`)**
   - `AstraUINativeAbi`: Zero-overhead `delegate* unmanaged[Cdecl]` bindings to `astra_ui_*`.
   - `UIRoot`, `UIPanel`, `UIComponent`, `RenderTreeBuilder`: `BuildHash()` / `StateHasChanged()` reconciliation and event bubbling.

3. **Roslyn `.razor` Source Generator (`managed/Astra.UI.Razor/Astra.UI.Razor.csproj`, `netstandard2.0`)**
   - Compiles `.razor` files (`@namespace`, `@inherits`, `@code`, `@if`, `@foreach`, `@onclick`, `id`, `class`, inline `style`, `@Expr`) into strongly-typed `UIComponent` C# classes at build time.

## Verification
```powershell
dotnet run --project modules\astra_ui\tests\AstraUITests.csproj -c Release
```
These tests run without the engine. CSS behaviour is native, and is covered by `tests/test_astra_ui_css.h` in an editor built with `tests=yes extra_suffix=_tests`:
```sh
bin/godot.linuxbsd.editor.x86_64._tests.mono --headless --test --test-case="*AstraUI*"
```
A change to a struct or signature in `astra_ui_abi.h` needs a new `ASTRA_UI_ABI_VERSION` and the same `ExpectedVersion` in `AstraUINativeAbi.cs`. Engine and managed assemblies must then be updated together: the managed runtime refuses another version and the UI stays off.
