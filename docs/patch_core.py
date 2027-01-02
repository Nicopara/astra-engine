#!/usr/bin/env python3
"""Wire compact CSS/theme and archive navigation into the generated core pages."""
from pathlib import Path
import re

SITE = Path(__file__).resolve().parent

ARCHIVE_NAV = """      <div class="nav-group-label">Knowledge Base</div>
      <details class="nav-folder"><summary>All Notes &amp; Archive</summary><ul class="nav-list">
        <li><a class="nav-link" href="{p}archive/index.html"><span>Index (all docs)</span></a></li>
        <li><a class="nav-link" href="{p}archive/index.html#g-kb-project"><span>Project notes</span></a></li>
        <li><a class="nav-link" href="{p}archive/index.html#g-kb-mistakes"><span>Mistakes &amp; fixes</span></a></li>
        <li><a class="nav-link" href="{p}archive/index.html#g-kb-research"><span>Research</span></a></li>
        <li><a class="nav-link" href="{p}archive/index.html#g-kb-ddgi"><span>DDGI</span></a></li>
        <li><a class="nav-link" href="{p}archive/index.html#g-kb-successes"><span>Successes</span></a></li>
        <li><a class="nav-link" href="{p}archive/index.html#g-engine-docs"><span>Engine docs</span></a></li>
        <li><a class="nav-link" href="{p}archive/index.html#g-module-readmes"><span>Module READMEs</span></a></li>
      </ul></details>
"""


def patch(path: Path, prefix: str):
    s = path.read_text(encoding="utf-8")
    changed = False
    if 'class="compact-mode"' not in s:
        s = s.replace('<html lang="en">', '<html lang="en" class="compact-mode" data-theme="dark">', 1)
        changed = True
    if "assets/compact.css" not in s:
        old = f'<link rel="stylesheet" href="{prefix}assets/style.css" />'
        if old in s:
            s = s.replace(
                old,
                old + f'\n  <link rel="stylesheet" href="{prefix}assets/compact.css?v=2" />\n'
                      f'  <script src="{prefix}assets/compact-init.js?v=2"></script>',
                1,
            )
            changed = True
    # remap asset paths for pages in pages/
    if prefix:
        remapped = re.sub(r'(?:src|href)="assets/([^"]+)"', lambda m: f'{prefix}assets/{m.group(1)}', s)
        if remapped != s:
            s = remapped
            changed = True
    if f'src="{prefix}assets/archive-search-index.js"' not in s:
        old = f'<script src="{prefix}assets/search-index.js"></script>'
        if old in s:
            s = s.replace(
                old,
                old + f'\n  <script src="{prefix}assets/archive-search-index.js"></script>',
                1,
            )
            changed = True
    if f'href="{prefix}archive/index.html"' not in s:
        s = s.replace("      </nav>", ARCHIVE_NAV.format(p=prefix) + "      </nav>", 1)
        changed = True
    if changed:
        path.write_text(s, encoding="utf-8")


patch(SITE / "index.html", "")
for p in sorted((SITE / "pages").glob("*.html")):
    patch(p, "../")
print("core pages patched")
