# Astra.UI (`modules/astra_ui/`)

Low-latency *s&box*-style retained UI engine for **Ad Astra Engine** (`astra-engine`), combining:

1. **Native C++ Core (`modules/astra_ui/`)**
   - **Layout:** Meta Yoga v3.2.2 (`thirdparty/yoga/`) C++ Flexbox layout solver.
   - **CSS Engine (`style/astra_ui_css.*`):** Selector matching (`tag`, `.class`, `#id`, `:hover`, `:active`, `:focus`), `--var()` custom properties, `box-shadow`, `transform: translate()/scale()`, `overflow: hidden/scroll`, and smooth `transition` interpolation.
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
