# Astra.UI (`modules/astra_ui/`)

Low-latency *s&box*-style retained UI engine for **Ad Astra Engine** (`astra-engine`), combining:

1. **Native C++ Core (`modules/astra_ui/`)**
   - **Layout:** Meta Yoga v3.2.2 (`thirdparty/yoga/`) C++ Flexbox layout solver.
   - **CSS Engine (`style/astra_ui_css.*`):** Selector matching (`tag`, `.class`, `#id`, `:hover`, `:active`, `:focus`), `--var()` custom properties, `box-shadow`, `transform: translate()/scale()`, `overflow: hidden/scroll`, and smooth `transition` interpolation.
     - `:hover` and `:active` match the panel under the pointer and all its ancestors; `:focus` matches only the focused panel.
     - `color`, `font-size`, `font-family` and `font-weight` inherit from any parent except the root panel. A panel styled with a `UIStyleNative` struct sets all of these but the font family itself.
     - `font-weight` takes `normal`, `bold` or a number; `b` and `strong` are 700. From 600 up, text uses the family's bold `@font-face` (one with `font-weight: 600` or more), or an emboldened regular face if there is none.
     - Colors: `#rgb`, `#rgba`, `#rrggbb`, `#rrggbbaa`, `rgb()`, `rgba()` and the CSS color names. `font-size` takes `px`, `rem` (16 px) and `em` (of the parent's size). A `color`, `font-size` or `font-family` value that isn't understood leaves the default instead of inheriting, except on `p`, `span`, `b`, `strong` and `em`.
     - `text-shadow: <x> <y> [<blur>] <color>` takes a comma-separated list of up to 8 (later ones are dropped), or `none`, and inherits like `color`. Four shadows without blur make an outline: `-1px -1px 0 #000, 1px -1px 0 #000, -1px 1px 0 #000, 1px 1px 0 #000`. A blur is approximated with stacked glyph outlines.
     - `@keyframes` (`from`, `to`, `<n>%`, also inside `@media`) with `animation` or its longhands: name, duration, delay, timing function (`linear`, `ease`, `ease-in`, `ease-out`, `ease-in-out`), iteration count, direction and fill mode. It animates `background-color`, `border-color`, `color`, `opacity`, `transform`, `width`, `height` and their `min-`/`max-` forms; other properties in a keyframe are ignored. One animation per panel. It restarts only when `animation-name` changes.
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
