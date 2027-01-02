#!/usr/bin/env python3
"""
Deterministic zero-dependency generator for Ad Astra Engine offline HTML + TXT docs.
Reads docs/txt/*.txt and generates:
  - docs/index.html
  - docs/pages/<slug>.html
  - docs/assets/search-index.js
  - docs/astra-engine-all.txt
"""

from __future__ import annotations

import hashlib
import html
import json
import random
import re
from pathlib import Path

DOCS_DIR = Path(__file__).resolve().parent
ROOT_DIR = DOCS_DIR.parent
MODULES_DIR = ROOT_DIR / "modules"
TXT_DIR = DOCS_DIR / "txt"
PAGES_DIR = DOCS_DIR / "pages"
ASSETS_DIR = DOCS_DIR / "assets"

TAB_MODULE_MAP = {
    "astra-mcp": ["astra_mcp"],
    "astra-audio": ["astra_audio", "astra_dsp", "interactive_music"],
    "animation-and-physx": ["astra_animation", "astra_physx_abi", "godot_physx"],
    "rendering-and-world": ["osc_gi", "weather", "level_streaming", "texture_streaming"],
    "core-performance": ["objectdb_profiler"],
    "astra-core-and-world": ["astra_core", "astra_world", "astra_horde_nav"],
    "astra-ui": ["astra_ui"],
    "astra-net": ["astra_net"],
    "astra-lod": ["astra_lod"],
    "astra-particles-and-slang": ["astra_particles"],
    "astra-fire": ["astra_fire"],
    "astra-atmosphere": ["astra_atmosphere"],
    "astra-voxel": ["astra_voxel"],
    "astra-ai": ["astra_ai", "astra_horde_nav"],
    "astra-abp": ["astra_animation"],
    "astra-feel": ["astra_feel"],
    "astra-pcg": ["astra_pcg"],
}

MCP_FILE_SLUG_OVERRIDE = {
    "AstraUiMcp.cs": "astra-ui",
    "AstraPoseWarpingMcp.cs": "animation-and-physx",
    "AstraSystemMonitorMcp.cs": "astra-core-and-world",
}


def humanize_ident(name: str) -> str:
    s = re.sub(r"^(astra_ui_|astra_|arch_)", "", name)
    s = re.sub(r"([a-z0-9])([A-Z])", r"\1 \2", s).replace("_", " ").strip()
    if not s:
        return name
    return s[0].upper() + s[1:]


def slugify_group(name: str) -> str:
    return re.sub(r"[^A-Za-z0-9]+", "-", name).strip("-").lower()


def extract_classdb_methods(mod_dir: Path) -> list[dict]:
    items = []
    seen = set()
    pat = re.compile(
        r'ClassDB::bind_(?:static_)?method\(\s*(?:"[A-Za-z0-9_]+"\s*,\s*)?D_METHOD\(\s*"([^"]+)"([^)]*)\)\s*,\s*&([A-Za-z0-9_]+)::([A-Za-z0-9_]+)'
    )
    for p in sorted(mod_dir.rglob("*.cpp")):
        if any(x in p.parts for x in ("tests", "thirdparty", "obj", "bin")):
            continue
        try:
            txt = p.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        for m in pat.finditer(txt):
            method_name = m.group(1)
            raw_args = m.group(2)
            cls_name = m.group(3)
            args = re.findall(r'"([^"]+)"', raw_args)
            key = (cls_name, method_name)
            if key in seen:
                continue
            seen.add(key)
            sig = f"{cls_name}.{method_name}({', '.join(args)})"
            items.append({
                "kind": "classdb",
                "group": cls_name,
                "name": method_name,
                "sig": sig,
                "desc": f"Godot ClassDB method on {cls_name}: {humanize_ident(method_name)}.",
                "copy": f"{method_name}({', '.join(args)})",
            })
    return items


def extract_c_abi(mod_dir: Path) -> list[dict]:
    items = []
    seen = set()
    pat = re.compile(
        r'^\s*(?:ASTRA_[A-Z0-9_]+_API|ARCH_[A-Z0-9_]+_API|ARCH_ABI_EXPORT|extern\s+"C"\s+[A-Za-z0-9_* ]+?)\s+([A-Za-z0-9_* ]+?)\s+([A-Za-z0-9_]+)\s*\(([^)]*)\)\s*;',
        re.M,
    )
    for p in sorted(mod_dir.rglob("*.h")):
        if any(x in p.parts for x in ("tests", "thirdparty", "obj", "bin")):
            continue
        if "abi" not in p.name.lower() and "c_api" not in p.name.lower():
            continue
        try:
            txt = p.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        for m in pat.finditer(txt):
            ret = " ".join(m.group(1).split())
            fn = m.group(2)
            params = " ".join(m.group(3).split())
            if fn in seen:
                continue
            seen.add(fn)
            items.append({
                "kind": "abi",
                "group": p.stem,
                "name": fn,
                "sig": f"{ret} {fn}({params})",
                "desc": f"In-process C ABI entry point ({p.name}): {humanize_ident(fn)}.",
                "copy": f"{fn}({params})",
            })
    return items


def extract_csharp_sdk(mod_dir: Path) -> list[dict]:
    items = []
    seen = set()
    managed = mod_dir / "managed"
    if not managed.exists():
        return items
    # Attribute each method to the nearest preceding type declaration in the
    # file, not the first type in the file: a file may declare several types
    # (e.g. UIColor, UIValue, UIStyleNative in AstraUINativeAbi.cs), and the
    # first-match rule mislabels later types' methods with the first type.
    type_pat = re.compile(
        r'public\s+(?:(?:static|sealed|partial|abstract|unsafe|readonly|ref)\s+)*'
        r'(class|struct|interface|enum|record(?:\s+class|\s+struct)?)\s+([A-Za-z0-9_]+)'
    )
    meth_pat = re.compile(
        r'^\s*public\s+(?:static\s+|virtual\s+|override\s+|async\s+|unsafe\s+)*([A-Za-z0-9_<>\[\]?,.\s]+?)\s+([A-Za-z0-9_]+)\s*\(([^)]*)\)',
        re.M,
    )
    for p in sorted(managed.rglob("*.cs")):
        if any(x in p.parts for x in ("obj", "bin", "tests", ".godot")):
            continue
        try:
            txt = p.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        type_decls = [(m.start(), m.group(1), m.group(2)) for m in type_pat.finditer(txt)]
        for m in meth_pat.finditer(txt):
            cls_name = p.stem
            for decl_pos, decl_kind, decl_name in type_decls:
                if decl_pos >= m.start():
                    break
                if decl_kind == "enum":
                    # Enums contain no methods; a method after an enum
                    # declaration belongs to the enclosing type declared
                    # before it, so keep the previous attribution.
                    continue
                cls_name = decl_name
            if not cls_name:
                continue
            ret = " ".join(m.group(1).split())
            fn = m.group(2)
            if fn in ("if", "for", "foreach", "while", "switch", "catch", "using", cls_name):
                continue
            if ret in ("class", "struct", "interface", "enum", "delegate", "event"):
                continue
            params = " ".join(m.group(3).split())
            key = (cls_name, fn)
            if key in seen:
                continue
            seen.add(key)
            items.append({
                "kind": "csharp",
                "group": cls_name,
                "name": fn,
                "sig": f"{ret} {cls_name}.{fn}({params})",
                "desc": f"Managed C# SDK method on {cls_name}: {humanize_ident(fn)}.",
                "copy": f"{cls_name}.{fn}({params})",
            })
    return items


def extract_mcp_tools_for_slug(slug: str) -> list[dict]:
    items = []
    seen = set()
    mod_names = set(TAB_MODULE_MAP.get(slug, []))
    scan_dirs = [MODULES_DIR / m for m in mod_names if (MODULES_DIR / m).exists()]
    # Include Astra.Mcp override files routed to this slug
    mcp_dir = MODULES_DIR / "astra_mcp"
    if mcp_dir.exists() and "astra_mcp" not in mod_names:
        for fname, target_slug in MCP_FILE_SLUG_OVERRIDE.items():
            if target_slug == slug:
                scan_dirs.append(mcp_dir)
                break

    pat_def = re.compile(
        r'new\s+AstraMcpToolDefinition\(\s*"([^"]+)"\s*,\s*"((?:\\"|[^"])*)"',
        re.S,
    )
    pat_reg = re.compile(
        r'RegisterTool(?:<[^>]+>)?\(\s*"([^"]+)"\s*,\s*"((?:\\"|[^"])*)"',
        re.S,
    )
    pat_fwd = re.compile(
        r'RegisterHostForwarder\(\s*[^,]+,\s*"([^"]+)"\s*,\s*"((?:\\"|[^"])*)"',
        re.S,
    )
    for d in scan_dirs:
        for p in sorted(d.rglob("*.cs")):
            if any(x in p.parts for x in ("obj", "bin", "tests", ".godot")):
                continue
            override = MCP_FILE_SLUG_OVERRIDE.get(p.name)
            if override is not None and override != slug:
                continue
            if d == mcp_dir and "astra_mcp" not in mod_names and override != slug:
                continue
            try:
                txt = p.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                continue
            for pat in (pat_def, pat_reg, pat_fwd):
                for m in pat.finditer(txt):
                    tname = m.group(1)
                    tdesc = m.group(2).replace('\\"', '"').strip()
                    if tname in seen:
                        continue
                    seen.add(tname)
                    rpc = json.dumps({
                        "jsonrpc": "2.0",
                        "id": 1,
                        "method": "tools/call",
                        "params": {"name": tname, "arguments": {}},
                    })
                    items.append({
                        "kind": "mcp",
                        "group": "MCP Commands",
                        "name": tname,
                        "sig": tname,
                        "desc": tdesc,
                        "copy": rpc,
                    })
    return items


def collect_tab_api(slug: str) -> dict:
    mod_names = TAB_MODULE_MAP.get(slug, [])
    classdb, abi, csharp = [], [], []
    for m in mod_names:
        mdir = MODULES_DIR / m
        if not mdir.exists():
            continue
        classdb.extend(extract_classdb_methods(mdir))
        abi.extend(extract_c_abi(mdir))
        csharp.extend(extract_csharp_sdk(mdir))
    mcp = extract_mcp_tools_for_slug(slug)
    return {"classdb": classdb, "abi": abi, "csharp": csharp, "mcp": mcp}


def render_api_and_mcp_section(slug: str, api_data: dict) -> tuple[str, str]:
    classdb = api_data["classdb"]
    abi = api_data["abi"]
    csharp = api_data["csharp"]
    mcp = api_data["mcp"]
    total = len(classdb) + len(abi) + len(csharp) + len(mcp)

    health_html = (
        '<div class="health-strip">'
        f'<span class="health-pill">ClassDB: <strong>{len(classdb)}</strong></span>'
        f'<span class="health-pill">C ABI: <strong>{len(abi)}</strong></span>'
        f'<span class="health-pill">C# SDK: <strong>{len(csharp)}</strong></span>'
        f'<span class="health-pill is-mcp">MCP Commands: <strong>{len(mcp)}</strong></span>'
        '</div>'
    )

    if total == 0:
        return health_html, (
            '<h2 id="api-mcp-reference">Supported Methods &amp; MCP Commands</h2>'
            '<p class="muted-note">No native ClassDB/C ABI/MCP bindings in this section; '
            'all engine nodes remain accessible via <code>Astra.Mcp</code> <code>arch_execute</code>.</p>'
        )

    parts = [
        '<h2 id="api-mcp-reference">Supported Methods &amp; MCP Commands</h2>',
        '<div class="api-toolbar">',
        '  <input class="api-filter-input" type="search" placeholder="Filter methods, classes, or MCP commands..." autocomplete="off" />',
        '  <div class="api-pills">',
        f'    <button type="button" class="api-pill active" data-kind="all">All ({total})</button>',
        f'    <button type="button" class="api-pill" data-kind="mcp">MCP ({len(mcp)})</button>',
        f'    <button type="button" class="api-pill" data-kind="classdb">ClassDB ({len(classdb)})</button>',
        f'    <button type="button" class="api-pill" data-kind="csharp">C# SDK ({len(csharp)})</button>',
        f'    <button type="button" class="api-pill" data-kind="abi">C ABI ({len(abi)})</button>',
        '  </div>',
        '</div>',
    ]

    if not mcp:
        parts.append(
            '<div class="mcp-empty-note" data-kind="mcp">'
            'No built-in MCP commands for this module — accessible via <code>Astra.Mcp</code> '
            '<code>arch_execute</code> / <code>ClassDB</code>.'
            '</div>'
        )

    grouped: dict[str, list[dict]] = {}
    for entry in mcp + classdb + csharp + abi:
        grouped.setdefault(entry["group"], []).append(entry)

    used_row_ids: set[str] = set()
    for gname, rows in grouped.items():
        open_attr = " open" if gname == "MCP Commands" else ""
        parts.append(f'<details class="api-group" data-group="{html.escape(gname)}"{open_attr}>')
        parts.append(f'<summary>{html.escape(gname)} <span class="api-count">{len(rows)}</span></summary>')
        parts.append('<div class="api-rows">')
        for r in rows:
            hay = f'{r["group"]} {r["name"]} {r["sig"]} {r["desc"]}'.lower()
            # Include the group in the row id: bare method names collide
            # across classes (e.g. SetTexture on UIPanel and
            # RenderTreeBuilder, get_root_id on AstraUIRoot and
            # AstraUIRoot3D), which made deep links ambiguous.
            group_slug = slugify_group(r["group"])
            base_row_id = f'api-{slug}-{group_slug}-{r["name"]}' if group_slug else f'api-{slug}-{r["name"]}'
            row_id = base_row_id
            suffix = 2
            while row_id in used_row_ids:
                row_id = f"{base_row_id}-{suffix}"
                suffix += 1
            used_row_ids.add(row_id)
            parts.append(
                f'<div class="api-row" data-kind="{r["kind"]}" data-search="{html.escape(hay)}" id="{html.escape(row_id)}">'
                f'  <div class="api-row-head">'
                f'    <span class="api-kind kind-{r["kind"]}">{r["kind"].upper()}</span>'
                f'    <code class="api-sig">{html.escape(r["sig"])}</code>'
                f'    <button type="button" class="api-copy-btn" data-copy="{html.escape(r["copy"])}">Copy</button>'
                f'  </div>'
                f'  <div class="api-desc">{html.escape(r["desc"])}</div>'
                f'</div>'
            )
        parts.append('</div></details>')

    return health_html, "\n".join(parts)

SVG_DIAGRAMS = {
    "astra_architecture": """
<div class="diagram-card">
<svg viewBox="0 0 860 270" width="100%" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="Ad Astra Engine Architecture">
  <rect x="8" y="8" width="844" height="254" rx="10" fill="#0b0f17" stroke="#232d40"/>
  <rect x="28" y="26" width="804" height="48" rx="8" fill="#141e30" stroke="#355182"/>
  <text x="430" y="47" fill="#eef4ff" font-family="Segoe UI, sans-serif" font-size="14" font-weight="700" text-anchor="middle">Game Layer (.NET 10 / C# + GodotSharp 4.8)</text>
  <text x="430" y="64" fill="#8fb7ff" font-family="Consolas, monospace" font-size="11.5" text-anchor="middle">Built-in GodotSharp (AstraAudio, AstraCore, AstraWorld, AstraUIRoot) + Managed SDKs (Astra.Mcp, Astra.UI, Astra.Dsp, Astra.HordeNav)</text>

  <rect x="28" y="96" width="254" height="72" rx="8" fill="#111a28" stroke="#2b4269"/>
  <text x="155" y="120" fill="#63b3ff" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">Astra.Mcp 2.0 (2026-07-28)</text>
  <text x="155" y="139" fill="#c5d1e5" font-family="Consolas, monospace" font-size="11" text-anchor="middle">HTTP/SSE + Code Mode + Tasks</text>
  <text x="155" y="155" fill="#8f9db5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">Unity-style AstraMcp API</text>

  <rect x="303" y="96" width="254" height="72" rx="8" fill="#111a28" stroke="#285948"/>
  <text x="430" y="120" fill="#3dd68c" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">Built-in ClassDB Modules</text>
  <text x="430" y="139" fill="#c5d1e5" font-family="Consolas, monospace" font-size="11" text-anchor="middle">astra_audio | astra_core | astra_world</text>
  <text x="430" y="155" fill="#8f9db5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">Gravity, Chunk Sim, optional Vercidium + OpenAL</text>

  <rect x="578" y="96" width="254" height="72" rx="8" fill="#111a28" stroke="#5b4628"/>
  <text x="705" y="120" fill="#f0b44c" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">In-Process C ABIs</text>
  <text x="705" y="139" fill="#c5d1e5" font-family="Consolas, monospace" font-size="11" text-anchor="middle">astra_animation | astra_ui</text>
  <text x="705" y="155" fill="#8f9db5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">astra_dsp | astra_horde_nav | arch_physx</text>

  <rect x="28" y="190" width="804" height="54" rx="8" fill="#131720" stroke="#2a3448"/>
  <text x="430" y="213" fill="#eef4ff" font-family="Segoe UI, sans-serif" font-size="13.5" font-weight="700" text-anchor="middle">Ad Astra Native Engine Core (Godot 4.8 C++ + Vulkan + PhysX 5)</text>
  <text x="430" y="231" fill="#8f9db5" font-family="Consolas, monospace" font-size="11" text-anchor="middle">osc_gi / DDGI | Path Tracer | XeSS 3.0.2 &amp; FSR | weather &amp; WindServer | level_streaming | PS3 XMB Theme</text>

  <line x1="155" y1="74" x2="155" y2="96" stroke="#355182" stroke-width="1.5"/>
  <line x1="430" y1="74" x2="430" y2="96" stroke="#355182" stroke-width="1.5"/>
  <line x1="705" y1="74" x2="705" y2="96" stroke="#355182" stroke-width="1.5"/>
  <line x1="155" y1="168" x2="155" y2="190" stroke="#355182" stroke-width="1.5"/>
  <line x1="705" y1="168" x2="705" y2="190" stroke="#5b4628" stroke-width="1.5"/>
</svg>
</div>
""",
    "astra_mcp_flow": """
<div class="diagram-card">
<svg viewBox="0 0 860 220" width="100%" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="Astra.Mcp 2.0 Stateless Request Flow">
  <rect x="8" y="8" width="844" height="204" rx="10" fill="#0b0f17" stroke="#232d40"/>
  <rect x="24" y="56" width="180" height="96" rx="8" fill="#141e30" stroke="#355182"/>
  <text x="114" y="84" fill="#63b3ff" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">AI Agent / Client</text>
  <text x="114" y="106" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">MCP-Protocol-Version:</text>
  <text x="114" y="121" fill="#3dd68c" font-family="Consolas, monospace" font-size="11" text-anchor="middle">2026-07-28</text>
  <text x="114" y="138" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">Mcp-Method + Mcp-Name</text>

  <rect x="250" y="56" width="210" height="96" rx="8" fill="#111a28" stroke="#2b4269"/>
  <text x="355" y="82" fill="#eef4ff" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">AstraMcpHttpHost</text>
  <text x="355" y="103" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">SHA-256 FixedTime Token</text>
  <text x="355" y="120" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">Loopback Origin Guard</text>
  <text x="355" y="137" fill="#3dd68c" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">SSE subscriptions/listen</text>

  <rect x="506" y="24" width="326" height="68" rx="8" fill="#10211c" stroke="#285948"/>
  <text x="669" y="48" fill="#3dd68c" font-family="Segoe UI, sans-serif" font-size="12.5" font-weight="700" text-anchor="middle">Worker-Thread Fast Path (Zero Frame Wait)</text>
  <text x="669" y="67" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">server/discover, tools/list, arch_search, tasks/get</text>

  <rect x="506" y="114" width="326" height="72" rx="8" fill="#1d1810" stroke="#5b4628"/>
  <text x="669" y="138" fill="#f0b44c" font-family="Segoe UI, sans-serif" font-size="12.5" font-weight="700" text-anchor="middle">Main-Thread Queue + Task Manager</text>
  <text x="669" y="157" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">arch_execute, Scene/ECS, Native ABI Capture</text>
  <text x="669" y="173" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">MRTR input_required | resultType: "task"</text>

  <line x1="204" y1="104" x2="250" y2="104" stroke="#63b3ff" stroke-width="1.6"/>
  <line x1="460" y1="84" x2="506" y2="58" stroke="#3dd68c" stroke-width="1.6"/>
  <line x1="460" y1="124" x2="506" y2="150" stroke="#f0b44c" stroke-width="1.6"/>
</svg>
</div>
""",
    "astra_ui_pipeline": """
<div class="diagram-card">
<svg viewBox="0 0 860 215" width="100%" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="Astra.UI 3-Layer Pipeline">
  <rect x="8" y="8" width="844" height="199" rx="10" fill="#0b0f17" stroke="#232d40"/>

  <rect x="24" y="34" width="244" height="146" rx="8" fill="#141e30" stroke="#355182"/>
  <text x="146" y="60" fill="#63b3ff" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">1. Astra.UI.Razor (Build Time)</text>
  <text x="146" y="84" fill="#c5d1e5" font-family="Consolas, monospace" font-size="11" text-anchor="middle">.razor + .razor.css</text>
  <text x="146" y="106" fill="#8f9db5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">Roslyn IIncrementalGenerator</text>
  <text x="146" y="126" fill="#3dd68c" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">BuildRenderTree + ScopedCss</text>
  <text x="146" y="148" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">Zero Reflection &bull; AOT Safe</text>

  <rect x="308" y="34" width="244" height="146" rx="8" fill="#10211c" stroke="#285948"/>
  <text x="430" y="60" fill="#3dd68c" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">2. Astra.UI (C# .NET 10)</text>
  <text x="430" y="84" fill="#c5d1e5" font-family="Consolas, monospace" font-size="11" text-anchor="middle">UIComponent + UIPanel</text>
  <text x="430" y="106" fill="#8f9db5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">BuildHash() / StateHasChanged()</text>
  <text x="430" y="126" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">Input, Select, Checkbox, Slider</text>
  <text x="430" y="148" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">delegate* unmanaged[Cdecl]</text>

  <rect x="592" y="34" width="244" height="146" rx="8" fill="#1d1810" stroke="#5b4628"/>
  <text x="714" y="60" fill="#f0b44c" font-family="Segoe UI, sans-serif" font-size="13" font-weight="700" text-anchor="middle">3. modules/astra_ui/ (C++)</text>
  <text x="714" y="84" fill="#c5d1e5" font-family="Consolas, monospace" font-size="11" text-anchor="middle">Yoga v3.2.2 Flexbox Solver</text>
  <text x="714" y="106" fill="#8f9db5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">CSS Cascade + Transitions</text>
  <text x="714" y="126" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">RenderingServer + Font Batcher</text>
  <text x="714" y="148" fill="#3dd68c" font-family="Consolas, monospace" font-size="10" text-anchor="middle">FG-Isolated HUD Viewport</text>

  <line x1="268" y1="107" x2="308" y2="107" stroke="#63b3ff" stroke-width="1.8"/>
  <line x1="552" y1="107" x2="592" y2="107" stroke="#3dd68c" stroke-width="1.8"/>
</svg>
</div>
""",
    "mpm_blob_attractors": """
<div class="diagram-card">
<svg viewBox="0 0 860 220" width="100%" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="MPM Blob Attractors Pipeline">
  <rect x="8" y="8" width="844" height="204" rx="10" fill="#0b0f17" stroke="#232d40"/>
  <text x="430" y="28" fill="#8f9db5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">BlobAttractors: CPU upload &#8594; std430 buffer &#8594; g2p shell springs &#8594; isosurface slime</text>

  <rect x="24" y="40" width="185" height="128" rx="8" fill="#141e30" stroke="#355182"/>
  <text x="116" y="64" fill="#63b3ff" font-family="Segoe UI, sans-serif" font-size="12.5" font-weight="700" text-anchor="middle">CPU Attractors</text>
  <text x="116" y="86" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">set_blob_attractors()</text>
  <text x="116" y="103" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">PackedFloat32Array</text>
  <text x="116" y="120" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">stride 4: x, y, z, w</text>
  <text x="116" y="137" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">max 32 attractors</text>
  <text x="116" y="154" fill="#3dd68c" font-family="Consolas, monospace" font-size="10" text-anchor="middle">per blob batch</text>

  <rect x="233" y="40" width="185" height="128" rx="8" fill="#111a28" stroke="#2b4269"/>
  <text x="325" y="64" fill="#eef4ff" font-family="Segoe UI, sans-serif" font-size="12.5" font-weight="700" text-anchor="middle">GPU Buffer</text>
  <text x="325" y="86" fill="#63b3ff" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">buf_blob_attractors</text>
  <text x="325" y="103" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">binding = 16 | std430</text>
  <text x="325" y="120" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">1040 B = ivec4 meta</text>
  <text x="325" y="137" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">+ vec4 centers[32]</text>
  <text x="325" y="154" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">+ vec4 vels[32]</text>

  <rect x="442" y="40" width="185" height="128" rx="8" fill="#10211c" stroke="#285948"/>
  <text x="534" y="64" fill="#3dd68c" font-family="Segoe UI, sans-serif" font-size="12.5" font-weight="700" text-anchor="middle">mpm_bs_g2p.glsl</text>
  <text x="534" y="86" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">shell springs</text>
  <text x="534" y="103" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">spring_k to each center</text>
  <text x="534" y="120" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">tether force</text>
  <text x="534" y="137" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">holds blob cohesion</text>
  <text x="534" y="154" fill="#3dd68c" font-family="Consolas, monospace" font-size="10" text-anchor="middle">cohesive MLS-MPM</text>

  <rect x="651" y="40" width="185" height="128" rx="8" fill="#1d1810" stroke="#5b4628"/>
  <text x="743" y="64" fill="#f0b44c" font-family="Segoe UI, sans-serif" font-size="11.5" font-weight="700" text-anchor="middle">RENDER_MODE_ISOSURFACE</text>
  <text x="743" y="86" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10.5" text-anchor="middle">Slime merging</text>
  <text x="743" y="103" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">mitosis / splitting</text>
  <text x="743" y="120" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">morphing targets</text>
  <text x="743" y="137" fill="#c5d1e5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">w = per-blob weight</text>
  <text x="743" y="154" fill="#3dd68c" font-family="Consolas, monospace" font-size="10" text-anchor="middle">smooth surfaced body</text>

  <line x1="209" y1="104" x2="233" y2="104" stroke="#63b3ff" stroke-width="1.6"/>
  <line x1="418" y1="104" x2="442" y2="104" stroke="#3dd68c" stroke-width="1.6"/>
  <line x1="627" y1="104" x2="651" y2="104" stroke="#f0b44c" stroke-width="1.6"/>

  <rect x="24" y="184" width="812" height="20" rx="6" fill="#131720" stroke="#2a3448"/>
  <text x="430" y="198" fill="#8f9db5" font-family="Consolas, monospace" font-size="10" text-anchor="middle">16 B ivec4 blob_meta + 512 B vec4 centers[32] + 512 B vec4 vels[32] = 1040 B, uploaded by set_blob_attractors()</text>
</svg>
</div>
""",
}


def inline_format(text: str) -> str:
    escaped = html.escape(text, quote=False)
    escaped = re.sub(r"`([^`]+)`", lambda m: f"<code>{m.group(1)}</code>", escaped)
    escaped = re.sub(r"\*\*([^*]+)\*\*", lambda m: f"<strong>{m.group(1)}</strong>", escaped)
    return escaped


def parse_txt_doc(path: Path) -> dict:
    raw = path.read_text(encoding="utf-8").replace("\r\n", "\n")
    lines = raw.split("\n")
    meta = {
        "title": path.stem,
        "slug": path.stem,
        "category": "Docs",
        "order": 99,
        "summary": "",
        "txt_name": path.name,
        "raw": raw,
    }
    body_start = 0
    for idx, line in enumerate(lines):
        if not line.strip():
            body_start = idx + 1
            break
        if ":" in line:
            k, v = line.split(":", 1)
            key = k.strip().lower()
            val = v.strip()
            if key == "order":
                meta["order"] = int(val)
            elif key in ("title", "slug", "category", "summary"):
                meta[key] = val
    meta["body_lines"] = lines[body_start:]
    return meta


def render_body(lines: list[str]) -> tuple[str, str, list[tuple[str, str]]]:
    html_parts: list[str] = []
    plain_parts: list[str] = []
    headings: list[tuple[str, str]] = []
    i = 0
    n = len(lines)

    while i < n:
        line = lines[i]
        stripped = line.strip()

        if not stripped:
            i += 1
            continue

        if stripped.startswith("=== ") and stripped.endswith(" ==="):
            title = stripped[4:-4].strip()
            plain_parts.append(title)
            # Top-level title already rendered in page header
            i += 1
            continue

        if stripped.startswith("--- ") and stripped.endswith(" ---"):
            heading = stripped[4:-4].strip()
            anchor = re.sub(r"[^a-z0-9]+", "-", heading.lower()).strip("-")
            headings.append((anchor, heading))
            html_parts.append(f'<h2 id="{anchor}">{inline_format(heading)}</h2>')
            plain_parts.append(heading)
            i += 1
            continue

        if stripped.startswith("[SVG:") and stripped.endswith("]"):
            key = stripped[5:-1].strip()
            if key in SVG_DIAGRAMS:
                html_parts.append(SVG_DIAGRAMS[key])
            i += 1
            continue

        if stripped in ("[NOTE]", "[TIP]", "[IMPORTANT]"):
            kind = stripped[1:-1].lower()
            label = stripped[1:-1]
            i += 1
            callout_lines = []
            while i < n and lines[i].strip():
                callout_lines.append(lines[i].strip())
                i += 1
            body_txt = " ".join(callout_lines)
            plain_parts.append(body_txt)
            html_parts.append(
                f'<div class="callout {kind}"><div class="callout-title">{label}</div>'
                f'<p style="margin:0">{inline_format(body_txt)}</p></div>'
            )
            continue

        if stripped.startswith("```"):
            lang = stripped[3:].strip()
            i += 1
            code_lines = []
            while i < n and not lines[i].strip().startswith("```"):
                code_lines.append(lines[i])
                i += 1
            i += 1
            code_str = "\n".join(code_lines)
            plain_parts.append(code_str)
            lang_attr = f' class="language-{html.escape(lang)}"' if lang else ""
            html_parts.append(
                f'<div class="code-wrap"><button class="copy-btn" type="button">Copy</button>'
                f'<pre><code{lang_attr}>{html.escape(code_str)}</code></pre></div>'
            )
            continue

        if stripped.startswith("|") and stripped.endswith("|"):
            table_rows = []
            while i < n and lines[i].strip().startswith("|") and lines[i].strip().endswith("|"):
                cells = [c.strip() for c in lines[i].strip()[1:-1].split("|")]
                table_rows.append(cells)
                i += 1
            if len(table_rows) >= 2 and all(re.fullmatch(r"[:\-\s]+", c) for c in table_rows[1]):
                header = table_rows[0]
                rows = table_rows[2:]
            else:
                header = table_rows[0]
                rows = table_rows[1:]
            t_html = ["<table><thead><tr>"]
            for h in header:
                t_html.append(f"<th>{inline_format(h)}</th>")
                plain_parts.append(h)
            t_html.append("</tr></thead><tbody>")
            for row in rows:
                t_html.append("<tr>")
                for c in row:
                    t_html.append(f"<td>{inline_format(c)}</td>")
                    plain_parts.append(c)
                t_html.append("</tr>")
            t_html.append("</tbody></table>")
            html_parts.append("".join(t_html))
            continue

        if stripped.startswith("- "):
            items = []
            while i < n and lines[i].strip().startswith("- "):
                item_txt = lines[i].strip()[2:].strip()
                items.append(item_txt)
                plain_parts.append(item_txt)
                i += 1
            html_parts.append("<ul>" + "".join(f"<li>{inline_format(x)}</li>" for x in items) + "</ul>")
            continue

        if re.match(r"^\d+\.\s+", stripped):
            para = [stripped]
            i += 1
            while i < n and lines[i].strip() and not lines[i].strip().startswith(("===", "---", "```", "|", "-", "[")):
                if re.match(r"^\d+\.\s+", lines[i].strip()):
                    break
                para.append(lines[i].strip())
                i += 1
            txt = " ".join(para)
            plain_parts.append(txt)
            html_parts.append(f"<p>{inline_format(txt)}</p>")
            continue

        para_lines = [stripped]
        i += 1
        while i < n and lines[i].strip() and not lines[i].strip().startswith(("===", "---", "```", "|", "- ", "[")):
            para_lines.append(lines[i].strip())
            i += 1
        txt = " ".join(para_lines)
        plain_parts.append(txt)
        html_parts.append(f"<p>{inline_format(txt)}</p>")

    return "\n".join(html_parts), " ".join(plain_parts), headings


PAGE_EXAMS: dict[str, list[dict]] = {
    "index": [
        {
            "q": "Which three custom modules expose built-in GodotSharp bindings directly in `using Godot;`?",
            "options": [
                "astra_audio, astra_core, and astra_world",
                "astra_mcp, astra_dsp, and astra_ui",
                "osc_gi, weather, and texture_streaming",
                "astra_physx_abi, astra_animation, and astra_horde_nav",
            ],
            "answer": 0,
            "explain": "astra_audio, astra_core, and astra_world register native ClassDB types directly into GodotSharp.",
        },
        {
            "q": "Which protocol version does `modules/astra_mcp/` implement?",
            "options": [
                "MCP 1.0 (2024-11-05)",
                "MCP 2.0 (2026-07-28)",
                "gRPC / Protobuf v3",
                "OpenAPI 3.1 JSON-RPC",
            ],
            "answer": 1,
            "explain": "modules/astra_mcp/ implements the stateless MCP 2.0 (2026-07-28) specification.",
        },
        {
            "q": "How are modules like `astra_animation`, `astra_ui`, `astra_dsp`, `astra_horde_nav`, and `astra_physx_abi` exposed to C#?",
            "options": [
                "Over local HTTP REST endpoints",
                "Through GDScript wrapper autoloads",
                "Via in-process C ABIs (NativeLibrary.GetMainProgramHandle())",
                "By spawning child worker processes per call",
            ],
            "answer": 2,
            "explain": "High-frequency native modules export POD C ABIs resolved in-process via NativeLibrary.GetMainProgramHandle().",
        },
        {
            "q": "What does `docs/build_docs.py` generate from `docs/txt/*.txt`?",
            "options": [
                "Only PDF manuals",
                "Offline HTML pages, search-index.js, and astra-engine-all.txt",
                "Only C# XML doc comments",
                "SCons build configuration files",
            ],
            "answer": 1,
            "explain": "build_docs.py deterministically builds the 8 offline HTML pages, search-index.js, and astra-engine-all.txt.",
        },
    ],
    "build-and-sync": [
        {
            "q": "Why must you NEVER run `git merge uno-local/master` into `astra-engine`?",
            "options": [
                "uno-local uses Mercurial instead of Git",
                "uno targets Godot 4.7 while astra-engine is on Godot 4.8; only checkout modules/godot_physx",
                "uno-local does not contain PhysX 5",
                "Git refuses to merge forks with different remotes",
            ],
            "answer": 1,
            "explain": "uno targets Godot 4.7, so merging its master would overwrite 4.8 core changes; check out only modules/godot_physx.",
        },
        {
            "q": "What should you run after modifying C++ `ClassDB` bindings so C# sees the updated APIs?",
            "options": [
                "dotnet clean only",
                "--headless --generate-mono-glue modules/mono/glue followed by build_assemblies.py",
                "git checkout uno-local/master -- modules/mono",
                "Delete docs/assets/search-index.js",
            ],
            "answer": 1,
            "explain": "Mono glue generation and build_assemblies.py update GodotSharp with new C++ ClassDB classes and methods.",
        },
        {
            "q": "Why do `modules/astra_mcp/` and `modules/objectdb_profiler/` check `env.debug_features` in `config.py`?",
            "options": [
                "To disable PhysX in debug builds",
                "So editor/debug builds include introspection exports while shipping release templates strip them automatically",
                "To force OpenGL instead of Vulkan",
                "To skip building Mono assemblies",
            ],
            "answer": 1,
            "explain": "Debug/editor builds keep introspection tools available while release export templates strip them automatically.",
        },
        {
            "q": "Which SCons flags enable Intel XeSS 3.0.2 and AMD FSR 3 in the Windows .NET editor build?",
            "options": [
                "use_xess=yes use_fsr3=yes",
                "enable_upscalers=all",
                "xess_sdk=auto fsr=legacy",
                "use_dlss=yes use_metal=yes",
            ],
            "answer": 0,
            "explain": "The Windows SCons command passes use_xess=yes and use_fsr3=yes.",
        },
    ],
    "astra-mcp": [
        {
            "q": "Which legacy MCP methods are rejected with `-32601` by the stateless `2026-07-28` core?",
            "options": [
                "tools/call and resources/read",
                "initialize, ping, logging/setLevel, tasks/list, tasks/result, and resources/subscribe",
                "server/discover and prompts/list",
                "arch_search and arch_execute",
            ],
            "answer": 1,
            "explain": "The stateless 2026-07-28 core rejects legacy stateful/session methods like initialize, ping, and resources/subscribe with -32601.",
        },
        {
            "q": "Which requests execute immediately on HTTP worker threads without waiting for a Godot frame tick?",
            "options": [
                "Every PhysicsServer3D mutation",
                "server/discover, tools/list, resources/list, prompts/list, prompts/get, tasks/get|update|cancel, arch_search, and arch_task_status",
                "Only SSE notifications",
                "Only viewport PNG captures",
            ],
            "answer": 1,
            "explain": "Discovery, listing, task status/control, and arch_search run on the off-main-thread fast path.",
        },
        {
            "q": "What `resultType` does an approval-gated tool or mutating `arch_execute` pipeline return?",
            "options": [
                "\"pending_reboot\"",
                "\"input_required\" with a structured JSON Schema (_approved / approved)",
                "\"redirect\"",
                "\"binary_stream\"",
            ],
            "answer": 1,
            "explain": "Multi Round-Trip Requests (MRTR) return resultType: \"input_required\" with an approval JSON Schema.",
        },
        {
            "q": "How does `Astra.Mcp` verify `X-Arch-Mcp-Token` / Bearer auth on loopback `127.0.0.1`?",
            "options": [
                "Plain string == comparison",
                "Constant-time SHA-256 comparison (CryptographicOperations.FixedTimeEquals)",
                "Unencrypted cookie headers",
                "Windows registry lookup per request",
            ],
            "answer": 1,
            "explain": "It uses constant-time SHA-256 verification via CryptographicOperations.FixedTimeEquals on 127.0.0.1 only.",
        },
    ],
    "astra-audio": [
        {
            "q": "Where do `AstraAudioServer`, `AstraAudioSource3D`, `AstraAudioListener3D`, and `AstraAudioGeometry3D` live?",
            "options": [
                "In an external C# NuGet package",
                "Directly inside modules/astra_audio/ as native C++ ClassDB bindings exposed in GodotSharp",
                "Inside the game project's scripts only",
                "Inside modules/godot_physx/",
            ],
            "answer": 1,
            "explain": "All core spatial audio classes and Node3D components are native C++ ClassDB bindings in modules/astra_audio/.",
        },
        {
            "q": "How is the optional Vercidium Audio backend (`vaudionative.dll` / `VaudioAPI`) handled by `modules/astra_audio/`?",
            "options": [
                "FMOD Studio and Wwise are bundled instead",
                "Vercidium Audio is optional and not shipped; the default build uses an SDK-free stub, while OpenAL Soft (`soft_oal.dll` / `OpenALBackend`) is loaded at runtime",
                "DirectSound 8 is the only backend",
                "WebAudio API replaces OpenAL",
            ],
            "answer": 1,
            "explain": "Vercidium Audio is separately licensed and off by default (`vercidium_audio=no`); `modules/astra_audio/` builds a stub without its SDK and uses OpenAL Soft for playback.",
        },
        {
            "q": "What manual per-frame boilerplate is eliminated by `AstraAudioSource3D` and `AstraAudioListener3D`?",
            "options": [
                "Writing RegisterSource / UpdateListener glue in every Node3D script",
                "Compiling C++ shaders at runtime",
                "Creating PhysX raycasts manually",
                "Managing HTTP sockets",
            ],
            "answer": 0,
            "explain": "The native Node3D components automatically synchronize transforms and playback state with AstraAudioServer.",
        },
    ],
    "animation-and-physx": [
        {
            "q": "What does `astra_animation_apply_skeleton_pose_v2(...)` guarantee before mutating any bone?",
            "options": [
                "It runs on a background audio thread",
                "The entire batch is validated first, then applies 12B positions + 16B rotations while preserving per-bone scale",
                "It resets all bone scales to zero",
                "It converts Skeleton3D into a RigidBody3D",
            ],
            "answer": 1,
            "explain": "v2 validates the full batch first (thread, skeleton, bone count, finiteness) and preserves per-bone scale.",
        },
        {
            "q": "Which environment variable forces `astra_animation` to fall back to the managed implementation?",
            "options": [
                "ASTRA_DISABLE_ANIMATION_ABI=1",
                "ASTRA_FORCE_OPENAL=1",
                "NO_PHYSX_CACHE=1",
                "ASTRA_DISABLE_HORDE_NATIVE=1",
            ],
            "answer": 0,
            "explain": "ASTRA_DISABLE_ANIMATION_ABI=1 tests the managed fallback (ASTRA_DISABLE_HORDE_NATIVE=1 is for HordeNav).",
        },
        {
            "q": "What does `PhysXCloth3D.use_global_wind` do in `modules/godot_physx/`?",
            "options": [
                "Disables cloth collisions",
                "Makes PhysX cloth simulation sample the native WindServer global wind field automatically",
                "Bakes cloth into a static mesh",
                "Locks cloth to 2D",
            ],
            "answer": 1,
            "explain": "PhysXCloth3D.use_global_wind automatically samples the native WindServer wind field.",
        },
        {
            "q": "How many open-chained buckets does `astra_horde_spatial` use for O(1) neighbor separation and alignment?",
            "options": [
                "256 buckets",
                "1024 buckets",
                "8192 buckets",
                "65536 buckets",
            ],
            "answer": 2,
            "explain": "astra_horde_spatial uses 8192 open-chained buckets for O(1) crowd neighbor queries.",
        },
        {
            "q": "How do `BlobAttractors` drive cohesive MLS-MPM slime blobs and morphing?",
            "options": [
                "A per-particle CPU tick loop writes positions every frame",
                "`set_blob_attractors(PackedFloat32Array)` uploads up to 32 attractors into `buf_blob_attractors` at `binding = 16` (std430)",
                "A 1024x1024 RGBA noise texture is sampled in the g2p pass",
                "PhysX PBD joints are created between every particle pair",
            ],
            "answer": 1,
            "explain": "`BlobAttractors` packs `ivec4 blob_meta` + `vec4 centers[32]` + `vec4 vels[32]` (1040 B) at `binding = 16`; `mpm_bs_g2p.glsl` applies shell springs and tether forces for cohesive blob merging and morphing.",
        },
    ],
    "rendering-and-world": [
        {
            "q": "How does `modules/osc_gi/` avoid duplicating renderer instance databases?",
            "options": [
                "By exporting scenes to OBJ files first",
                "By reusing RenderRaytracing TLAS, geometry, material, and emitter state",
                "By disabling shadows in forward rendering",
                "By running only on CPU",
            ],
            "answer": 1,
            "explain": "OSC-GI reuses the renderer's RenderRaytracing TLAS/geometry/material/emitter state directly.",
        },
        {
            "q": "How are `libxess.dll` and AMD FidelityFX DLLs loaded by the engine?",
            "options": [
                "Statically linked into every .obj",
                "Loaded dynamically at runtime via LoadLibraryA / GetProcAddress, failing soft when absent",
                "Downloaded on startup from a CDN",
                "Loaded inside C# NuGet packages",
            ],
            "answer": 1,
            "explain": "Only SDK headers are compiled; runtime DLLs are loaded via LoadLibraryA/GetProcAddress and fail soft if missing.",
        },
        {
            "q": "What does `rendering/scaling_3d/fsr_version = \"auto\"` do?",
            "options": [
                "Disables FSR completely",
                "Selects the newest supported provider in FidelityFX SDK 2.4.0 (e.g. FSR 4.1.2 / 3.1 / 2.3.4)",
                "Forces 50% fixed resolution scale",
                "Switches to XeSS",
            ],
            "answer": 1,
            "explain": "\"auto\" selects the newest supported FidelityFX upscaler provider available on the GPU.",
        },
        {
            "q": "Which singleton exposes global wind speed, heading, gusts, swing, and turbulence to CPU and shaders?",
            "options": [
                "AstraClock",
                "WindServer (plus res://.builtin/wind.gdshaderinc)",
                "ObjectDBProfiler",
                "LevelStreamer3D",
            ],
            "answer": 1,
            "explain": "WindServer exposes global wind state to CPU sample(position) and shaders via res://.builtin/wind.gdshaderinc.",
        },
    ],
    "core-performance": [
        {
            "q": "What is strictly forbidden inside `ObjectDB::debug_objects(...)` spin-lock callbacks?",
            "options": [
                "Reading an ObjectID",
                "Allocating Godot Objects or calling back into ObjectDB",
                "Pushing structs into a pre-reserved LocalVector",
                "Inspecting StringName flags",
            ],
            "answer": 1,
            "explain": "Allocating Godot Objects or calling back into ObjectDB inside the spin lock can deadlock; collect lightweight IDs into a LocalVector first.",
        },
        {
            "q": "Why must `register_types.cpp` call at least one `extern \"C\" __declspec(dllexport)` symbol (such as `*_abi_version()`) during `MODULE_INITIALIZATION_LEVEL_SCENE`?",
            "options": [
                "To initialize Vulkan",
                "So the MSVC linker does not omit the unreferenced .obj from the final executable",
                "To enable C# async/await",
                "To register GDScript syntax highlighting",
            ],
            "answer": 1,
            "explain": "Without a referenced call from register_types.cpp, MSVC can strip the unreferenced .obj even when the build succeeds.",
        },
        {
            "q": "Which SCons flag builds the engine's C++ unit test executable?",
            "options": [
                "tests=yes",
                "run_ci=true",
                "unit_specs=all",
                "godot_test_mode=1",
            ],
            "answer": 0,
            "explain": "Passing tests=yes to SCons builds the C++ test runner (e.g., --test --test-case=\"*OSCGI*\").",
        },
    ],
    "astra-core-and-world": [
        {
            "q": "What does `AstraGravityServer` return by default when no planet or gravity box contains a position?",
            "options": [
                "(0, 0, 0) zero-G",
                "Flat-world default (0, -9.81, 0)",
                "(0, +9.81, 0)",
                "A random radial vector",
            ],
            "answer": 1,
            "explain": "AstraGravityServer defaults to standard flat-world gravity (0, -9.81, 0) outside registered planets/boxes.",
        },
        {
            "q": "Which three fixed-step tick rates does `AstraClock.Advance(delta)` accumulate into a `Vector3I`?",
            "options": [
                "30 Hz physics / 10 Hz AI / 1 Hz streaming",
                "60 Hz physics / 20 Hz AI / 5 Hz streaming",
                "120 Hz physics / 60 Hz AI / 30 Hz streaming",
                "240 Hz physics / 120 Hz AI / 60 Hz streaming",
            ],
            "answer": 1,
            "explain": "AstraClock returns (physicsTicks60Hz, aiTicks20Hz, streamTicks5Hz) as a Vector3I.",
        },
        {
            "q": "How does `AstraVirtualSimServer` keep farms and factories accurate when the player leaves for another planet?",
            "options": [
                "It keeps every planet's full 3D mesh and physics loaded in RAM forever",
                "Layer 1 O(1) timestamp catch-up + Layer 2 headless 5 Hz virtual graph and capped chunk anchors",
                "It pauses all non-active planets permanently",
                "It runs a separate Godot Editor instance per planet",
            ],
            "answer": 1,
            "explain": "AstraVirtualSimServer combines O(1) timestamp catch-up on chunk load with a 5 Hz headless virtual graph and capped chunk anchors.",
        },
        {
            "q": "Which file format stores 3D planet chunks and `last_sim_time` with Zstd compression in `AstraRegionStore`?",
            "options": [
                "planet_<id>.astrachunks",
                "world.sqlite3",
                "chunks.json.gz",
                "scene.tscn",
            ],
            "answer": 0,
            "explain": "AstraRegionStore uses planet_<id>.astrachunks for 3D chunks + last_sim_time and .archreg for sparse 32x32 2D regions.",
        },
        {
            "q": "How does `AstraGalaxyServer` support ~226,000 light-year galaxy scales while keeping `PhysX 5` and shaders in `float32`?",
            "options": [
                "It forces all PhysX bodies to use 128-bit floats",
                "Centered 1e12 m Vector3i galaxy sectors + double offsets, seamless SOI frame handoffs (EvaluatePlayerFrame), and sky-proxy projection (GetRenderProxy)",
                "It pauses orbits whenever the player moves",
                "It loads every planet as a single flat 2D heightmap",
            ],
            "answer": 1,
            "explain": "AstraGalaxyServer tracks 64-bit galactic/orbital coordinates, rebases local frames on SOI transitions, and projects distant bodies onto a scaled proxy sphere.",
        },
    ],
    "astra-ui": [
        {
            "q": "Which C++ layout engine powers Flexbox and box-model solving inside `modules/astra_ui/`?",
            "options": [
                "Godot VBoxContainer / HBoxContainer nodes",
                "Meta Yoga v3.2.2 (vendored in thirdparty/yoga/)",
                "Embedded Chromium (CEF) Blink",
                "NoesisGUI XAML",
            ],
            "answer": 1,
            "explain": "Astra.UI vendors Meta Yoga v3.2.2 in thirdparty/yoga/ and compiles it in C++20 behind a pure C ABI.",
        },
        {
            "q": "When does `Astra.UI.Razor` compile `.razor` markup and `.razor.css` stylesheets into C# `UIComponent` classes?",
            "options": [
                "At runtime via reflection on every frame",
                "At build time via a Roslyn IIncrementalGenerator",
                "Inside an external Node.js bundler",
                "Via GDScript eval()",
            ],
            "answer": 1,
            "explain": "Astra.UI.Razor is a Roslyn IIncrementalGenerator that emits BuildRenderTree and ScopedCss at compile time with zero reflection.",
        },
        {
            "q": "How does `AstraUIRoot` prevent UI optical-flow ghosting when Frame Generation is enabled on the 3D viewport?",
            "options": [
                "By disabling all CSS transitions",
                "By calling SetDedicatedHudViewport(true) to render into an isolated transparent viewport with frame_generation=false",
                "By spawning a separate OS window",
                "By converting every panel into a 3D MeshInstance3D",
            ],
            "answer": 1,
            "explain": "SetDedicatedHudViewport(true) isolates Astra.UI into a transparent viewport with frame_generation=false and exposes GetHudTextureRid() for post-FG compositing.",
        },
    ],
    "astra-atmosphere": [
        {
            "q": "How does `Astra.Atmosphere` evaluate altitude and up-normals across spherical planets?",
            "options": [
                "It assumes a flat +Y plane at Y = 0",
                "It computes radial altitude and up-normal from the nearest planet's 3D center and radius",
                "It samples a 2D heightmap texture",
                "It requires one WorldEnvironment node per kilometer",
            ],
            "answer": 1,
            "explain": "Astra.Atmosphere evaluates radial altitude = length(world_pos - planet_center) - radius_m and radial up = normalize(world_pos - planet_center).",
        },
    ],
    "astra-voxel": [
        {
            "q": "Which two meshing algorithms are supported by `astra_voxel_mesh_chunk`?",
            "options": [
                "Surface Nets and Dual Contouring QEF",
                "Delaunay 2D and SpriteBatch",
                "BSP Tree and Portal Culling",
                "Marching Squares and TileMap",
            ],
            "answer": 0,
            "explain": "AstraVoxelMesherMode provides SurfaceNets (0) for smooth organic terrain and DualContouringQef (1) for sharp features.",
        },
        {
            "q": "Which `astra-voxel` function meshes planetary water surfaces clipped against terrain SDF with half-open `[0, chunk_m)` vertical chunk ownership?",
            "options": [
                "astra_voxel_mesh_water_chunk",
                "astra_ui_panel_set_inline_css",
                "astra_lod_pack_impostors",
                "astra_horde_flow_create",
            ],
            "answer": 0,
            "explain": "astra_voxel_mesh_water_chunk evaluates smoothed corners, clips shore skirts against terrain SDF, and saves water chunks into .awtr alongside .avox.",
        },
        {
            "q": "How do `PhysXWaterSurface3D.shift_window` and `PhysXParticleFluid3D.set_voxel_sdf_collider` accelerate massive chunked water worlds?",
            "options": [
                "They simulate every ocean cubic meter globally with PBD particles",
                "shift_window translates GPU ripple buffers in place without wiping wakes while set_voxel_sdf_collider lets Vulkan MPM waterfalls collide with carved terrain SDFs",
                "They convert water into static opaque rocks",
                "They cast 16,000 CPU physics rays per frame",
            ],
            "answer": 1,
            "explain": "shift_window runs water_shift.glsl in place and updates cell_depth textures without raycasts, while set_voxel_sdf_collider feeds local terrain SDFs into Vulkan MPM.",
        },
        {
            "q": "What does `ASTRA_VOXEL_RESTORE_SPHERE = 2` do in `astra-voxel` edit ops?",
            "options": [
                "Fills a sphere with solid voxels",
                "Losslessly restores a sphere edit back to the untouched terrain snapshot across LOD0..LOD4",
                "Deletes every chunk inside the sphere radius",
                "Re-meshes only the sphere volume with Dual Contouring",
            ],
            "answer": 1,
            "explain": "ASTRA_VOXEL_RESTORE_SPHERE = 2 reverses sphere edits from the pristine per-LOD terrain snapshots, so carving leaves no residue on LOD0..LOD4.",
        },
    ],
    "astra-ai": [
        {
            "q": "Which `Astra.HordeNav` function fuses FlowField direction sampling with SpatialHash2D separation for crowd agents?",
            "options": [
                "astra_horde_eval_agents_batch",
                "astra_ai_query_eqs",
                "astra_voxel_scatter_chunk_grass",
                "astra_feel_step",
            ],
            "answer": 0,
            "explain": "astra_horde_eval_agents_batch (and AstraHordeNav.EvaluateAgentsBatch) fuses flow-field direction sampling with spatial-hash separation/alignment.",
        },
        {
            "q": "Which `Astra.AI` collective API splits and recombines biomass-governed swarms and slime colonies?",
            "options": [
                "`AstraAiCollective.TrySplit` and `Merge`",
                "`astra_horde_flow_create` and `Destroy`",
                "`AstraVoxelMesherMode.SurfaceNets`",
                "`AstraClock.Advance` and `Reset`",
            ],
            "answer": 0,
            "explain": "AstraAiCollective.TrySplit spawns a child colony when local biomass allows, and Merge recombines touching colonies, keeping swarm and slime populations biomass-governed.",
        },
    ],
    "astra-abp": [
        {
            "q": "Which C++ ClassDB node in `modules/astra_animation/` handles pelvis/spine orientation warping, ground adaptation, and foot-locking?",
            "options": [
                "AstraPoseWarping3D",
                "AstraUIRoot3D",
                "AstraSystemMonitor",
                "AstraVoxelPlanet",
            ],
            "answer": 0,
            "explain": "AstraPoseWarping3D subclasses TwoBoneIK3D and exposes orientation/stride warping, ground adaptation, and foot-locking to ClassDB.",
        },
    ],
    "astra-feel": [
        {
            "q": "Which single native call returns camera shake, time scale, FOV delta and haptic intensities for a frame?",
            "options": [
                "AstraFeelSystem.EvalSphereBlastBatch",
                "AstraFeelSystem.Step(dt)",
                "feel_wobbly_get_telemetry",
                "feel_trigger_hitstop",
            ],
            "answer": 1,
            "explain": "AstraFeelSystem.Step(dt) is the single per-frame native step that returns the feel step output.",
        },
    ],
}


def page_href(doc: dict, is_root: bool) -> str:
    if doc["slug"] == "index":
        return "index.html" if is_root else "../index.html"
    return f"pages/{doc['slug']}.html" if is_root else f"{doc['slug']}.html"


def build_html_page(doc: dict, docs: list[dict], idx: int, body_html: str, headings: list[tuple[str, str]], api_data: dict) -> tuple[str, str, str]:
    is_root = doc["slug"] == "index"
    base_prefix = "" if is_root else "../"
    txt_href = f"{base_prefix}txt/{doc['txt_name']}"
    bundle_href = f"{base_prefix}astra-engine-all.txt"
    health_html, api_html = render_api_and_mcp_section(doc["slug"], api_data) if doc["slug"] in TAB_MODULE_MAP else ("", "")

    # Group only contiguous runs were emitted before, which repeated the
    # same category label whenever docs interleaved categories. Group by
    # category (stable, first-appearance order) so each label appears once.
    nav_html_parts = []
    grouped_docs: dict[str, list[dict]] = {}
    for d in docs:
        grouped_docs.setdefault(d["category"], []).append(d)
    for cat, cat_docs in grouped_docs.items():
        nav_html_parts.append(f'<div class="nav-group-label">{html.escape(cat)}</div><ul class="nav-list">')
        for d in cat_docs:
            active_cls = " active" if d["slug"] == doc["slug"] else ""
            href = page_href(d, is_root)
            nav_html_parts.append(
                f'<li><a class="nav-link{active_cls}" data-slug="{html.escape(d["slug"])}" href="{href}"><span>{html.escape(d["title"])}</span></a></li>'
            )
        nav_html_parts.append("</ul>")

    exam_questions = PAGE_EXAMS.get(doc["slug"], [])
    # Deterministically shuffle options per question (seeded by slug +
    # question text) and remap the answer index: authored answer positions
    # are heavily biased (most pages put the correct option at index 1),
    # which makes the exam guessable without reading the page.
    shuffled_exams = []
    for qi, q in enumerate(exam_questions):
        order = list(range(len(q["options"])))
        seed_src = f"{doc['slug']}:{qi}:{q['q']}".encode("utf-8")
        random.Random(int(hashlib.sha256(seed_src).hexdigest()[:8], 16)).shuffle(order)
        shuffled_exams.append({
            **q,
            "options": [q["options"][i] for i in order],
            "answer": order.index(q["answer"]),
        })
    exam_json = json.dumps(shuffled_exams, ensure_ascii=False).replace("</", "<\\/")

    toc_items = [
        f'<li><a class="toc-link" href="#{anchor}">{html.escape(title)}</a></li>'
        for anchor, title in headings
    ]
    if api_html:
        toc_items.append('<li><a class="toc-link" href="#api-mcp-reference">Supported Methods &amp; MCP</a></li>')
    if exam_questions:
        toc_items.append('<li><a class="toc-link" href="#knowledge-exam">Knowledge Check Exam</a></li>')
    toc_html = (
        '<aside class="toc-rail" aria-label="On This Page">'
        '<div class="toc-title">On This Page</div>'
        f'<ul class="toc-list">{"".join(toc_items)}</ul>'
        '</aside>'
    ) if toc_items else ""

    exam_html = ""
    if exam_questions:
        exam_html = f"""
      <section id="knowledge-exam" class="exam-card" data-slug="{html.escape(doc['slug'])}">
        <div class="exam-header">
          <div>
            <h2 class="exam-title" style="border:none;margin:0;padding:0;">Knowledge Check Exam</h2>
            <p class="exam-subtitle">Pick an answer for each question and submit to test your mastery of this page.</p>
          </div>
          <span id="exam-best-pill" class="exam-best-pill">Not completed yet</span>
        </div>
        <div class="exam-questions"></div>
        <div id="exam-banner" class="exam-banner" role="status" aria-live="polite"></div>
        <div class="exam-actions">
          <button id="exam-submit-btn" class="exam-btn" type="button">Submit Exam</button>
          <button id="exam-retake-btn" class="exam-btn secondary" type="button" style="display:none;">Retake Exam</button>
        </div>
      </section>
      <script id="astra-exam-data" type="application/json">{exam_json}</script>
"""

    prev_link = ""
    next_link = ""
    if idx > 0:
        prev_doc = docs[idx - 1]
        prev_link = f'<a data-slug="{html.escape(prev_doc["slug"])}" href="{page_href(prev_doc, is_root)}">&larr; {html.escape(prev_doc["title"])}</a>'
    if idx + 1 < len(docs):
        next_doc = docs[idx + 1]
        next_link = f'<a data-slug="{html.escape(next_doc["slug"])}" href="{page_href(next_doc, is_root)}">{html.escape(next_doc["title"])} &rarr;</a>'

    main_inner_html = f"""        <div class="topbar">
          <span class="badge">{html.escape(doc['category'])}</span>
          <div class="topbar-actions">
            <span>Offline HTML + TXT Stack &bull; <a href="{txt_href}">View .txt source</a></span>
            <button type="button" class="print-btn">Print / PDF</button>
          </div>
        </div>
        <h1>{html.escape(doc['title'])}</h1>
        <p class="lead">{inline_format(doc['summary'])}</p>
        {health_html}

        {body_html}

        {api_html}

{exam_html}

        <div class="pager">
          <div>{prev_link}</div>
          <div>{next_link}</div>
        </div>"""

    full_html = f"""<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1" />
  <title>{html.escape(doc['title'])} — Ad Astra Engine Docs</title>
  <link rel="stylesheet" href="{base_prefix}assets/style.css" />
  <script src="{base_prefix}assets/ps3-stars.js?v=2" defer></script>
  <link rel="icon" href="{base_prefix}favicon.ico" />
</head>
<body data-base="{base_prefix}">
  <div id="reading-progress" class="reading-progress" aria-hidden="true"></div>
  <div class="galaxy-aurora" aria-hidden="true"></div>
  <canvas id="astra-galaxy-canvas" aria-hidden="true"></canvas>
  <canvas id="astra-confetti-canvas" aria-hidden="true"></canvas>
  <div class="layout">
    <aside class="sidebar">
      <div class="brand">
        <div class="brand-mark">AA</div>
        <div>
          <div class="brand-title">AD ASTRA ENGINE</div>
          <div class="brand-sub">Offline Docs &bull; Godot 4.8 + .NET 10</div>
        </div>
      </div>

      <div class="search-box">
        <input id="astra-search-input" class="search-input" type="search" placeholder="Search docs offline..." autocomplete="off" />
        <div id="astra-search-results" class="search-results"></div>
      </div>

      <div class="zoom-bar">
        <button type="button" id="astra-cmdk-btn" class="cmdk-trigger">Ctrl+K Jump</button>
        <button type="button" id="astra-zoom-out" class="zoom-btn" title="Zoom Out">A-</button>
        <span id="astra-zoom-val" class="zoom-val">100%</span>
        <button type="button" id="astra-zoom-in" class="zoom-btn" title="Zoom In">A+</button>
        <button type="button" id="astra-wide-btn" class="zoom-btn" title="Wide Reading Mode">Wide</button>
      </div>

      <nav aria-label="Documentation">
        {''.join(nav_html_parts)}
      </nav>

      <div class="mastery-box" id="astra-mastery-box">
        <div class="mastery-head">
          <span>Docs Mastery</span>
          <span id="astra-mastery-text">0/{len(docs)} exams</span>
        </div>
        <div class="mastery-track">
          <div class="mastery-fill" id="astra-mastery-fill"></div>
        </div>
      </div>

      <div class="sidebar-footer">
        <a class="pill-link" href="{txt_href}">Plain Text: {html.escape(doc['txt_name'])}</a>
        <a class="pill-link" href="{bundle_href}">All-in-One: astra-engine-all.txt</a>
      </div>
    </aside>

    <div class="main-shell">
      <main class="main">
{main_inner_html}
      </main>
      {toc_html}
    </div>
  </div>
  <script src="{base_prefix}assets/search-index.js"></script>
  <script src="{base_prefix}assets/api-index.js"></script>
  <script src="{base_prefix}assets/pages-bundle.js"></script>
  <script src="{base_prefix}assets/app.js"></script>
</body>
</html>
"""

    return full_html, main_inner_html, toc_html


def main() -> None:
    PAGES_DIR.mkdir(parents=True, exist_ok=True)
    ASSETS_DIR.mkdir(parents=True, exist_ok=True)

    docs = [parse_txt_doc(p) for p in sorted(TXT_DIR.glob("*.txt"))]
    docs.sort(key=lambda d: d["order"])
    active_page_files = {f"{d['slug']}.html" for d in docs if d["slug"] != "index"}
    for stale_html in PAGES_DIR.glob("*.html"):
        if stale_html.name not in active_page_files:
            stale_html.unlink()

    search_index = []
    api_index = []
    pages_bundle = {}
    bundle_parts = [
        "======================================================================",
        "AD ASTRA ENGINE (astra-engine) - COMPLETE OFFLINE DOCUMENTATION BUNDLE",
        "======================================================================",
        "",
    ]

    for idx, doc in enumerate(docs):
        api_data = collect_tab_api(doc["slug"])
        body_html, plain_text, headings = render_body(doc["body_lines"])
        out_html, main_inner_html, toc_html = build_html_page(doc, docs, idx, body_html, headings, api_data)
        out_path = (DOCS_DIR / "index.html") if doc["slug"] == "index" else (PAGES_DIR / f"{doc['slug']}.html")
        out_path.write_text(out_html, encoding="utf-8")

        rel_href = "index.html" if doc["slug"] == "index" else f"pages/{doc['slug']}.html"
        search_index.append({
            "slug": doc["slug"],
            "title": doc["title"],
            "summary": doc["summary"],
            "href": rel_href,
            "text": re.sub(r"\s+", " ", plain_text).strip(),
        })
        api_index.append({
            "slug": doc["slug"],
            "kind": "page",
            "group": doc["category"],
            "name": doc["title"],
            "sig": doc["title"],
            "desc": doc["summary"],
        })
        for bucket in ("mcp", "classdb", "csharp", "abi"):
            for entry in api_data[bucket]:
                api_index.append({
                    "slug": doc["slug"],
                    "kind": entry["kind"],
                    "group": entry["group"],
                    "name": entry["name"],
                    "sig": entry["sig"],
                    "desc": entry["desc"],
                })
        pages_bundle[doc["slug"]] = {
            "title": doc["title"],
            "txt_name": doc["txt_name"],
            "main_html": main_inner_html,
            "toc_html": toc_html,
        }

        bundle_parts.append(f"--- [{doc['order']:02d}] {doc['title']} ({doc['txt_name']}) ---")
        bundle_parts.append(doc["raw"].strip())
        bundle_parts.append("")

    search_js = "window.ASTRA_SEARCH_INDEX = " + json.dumps(search_index, ensure_ascii=False) + ";\n"
    (ASSETS_DIR / "search-index.js").write_text(search_js, encoding="utf-8")
    api_js = "window.ASTRA_API_INDEX = " + json.dumps(api_index, ensure_ascii=False).replace("</", "<\\/") + ";\n"
    (ASSETS_DIR / "api-index.js").write_text(api_js, encoding="utf-8")
    bundle_js = "window.ASTRA_PAGES = " + json.dumps(pages_bundle, ensure_ascii=False).replace("</", "<\\/") + ";\n"
    (ASSETS_DIR / "pages-bundle.js").write_text(bundle_js, encoding="utf-8")
    (DOCS_DIR / "astra-engine-all.txt").write_text("\n".join(bundle_parts), encoding="utf-8")
    print(f"Generated {len(docs)} HTML pages, {len(api_index)} API/MCP index entries, pages-bundle.js, search-index.js, and astra-engine-all.txt")


if __name__ == "__main__":
    main()
