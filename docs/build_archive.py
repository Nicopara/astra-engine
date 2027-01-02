#!/usr/bin/env python3
"""Build compact HTML pages for all Astra Engine markdown/txt notes.

Reads sources from the repository root, writes self-contained static pages
under docs/archive and extends the site's search index.
"""
from __future__ import annotations

import glob
import html
import json
import os
import re
from pathlib import Path
from urllib.parse import unquote

from markdown_it import MarkdownIt

SITE = Path(__file__).resolve().parent
ROOT = SITE.parent
ARCHIVE = SITE / "archive"
ASSETS = SITE / "assets"

MD = MarkdownIt("commonmark").enable("table").enable("strikethrough").disable(["html_block", "html_inline"])

TOP_GUIDES = ["README.md", "AGENTS.md", "ASTRA_BUILD.md", "CUSTOM_BUILD.md",
              "CONTRIBUTING.md", "CLAUDE.md", "LICENSE.txt"]

GROUPS = [
    ("Guides", lambda r: r in TOP_GUIDES),
    ("Engine Docs", lambda r: r.startswith("docs/") and not r.startswith("docs/txt/")),
    ("Knowledge Base", lambda r: r.startswith("kb/")),
    ("Module READMEs", lambda r: r.endswith("README.md") and not r in TOP_GUIDES),
]


def group_of(rel: str) -> str:
    for name, pred in GROUPS:
        if pred(rel):
            return name
    return "Other"


def topic_of(rel: str) -> str:
    grp = group_of(rel)
    if grp in ("Guides", "Engine Docs", "Module READMEs"):
        return grp
    parts = rel.split("/")
    if parts[0] == "kb" and len(parts) > 2:
        return "kb/" + parts[1]
    return grp


def slugify(text: str) -> str:
    s = re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")
    return s or "section"


def title_from_source(rel: str, text: str) -> str:
    if rel.endswith(".txt") and text.startswith("TITLE:"):
        for line in text.splitlines()[:12]:
            if line.startswith("TITLE:"):
                return line.split(":", 1)[1].strip()
    for line in text.splitlines()[:40]:
        m = re.match(r"^#\s+(.+?)\s*$", line)
        if m:
            return m.group(1).strip(" *")
    stem = Path(rel).stem
    return stem.replace("-", " ").replace("_", " ").title()


def strip_txt_meta(text: str) -> str:
    lines = text.splitlines()
    i = 0
    while i < len(lines) and lines[i].strip() and ":" in lines[i]:
        k = lines[i].split(":", 1)[0].strip()
        if not k.isupper():
            break
        i += 1
    body = lines[i:]
    out = []
    for line in body:
        m = re.match(r"^(===+)\s+(.*?)\s+\1$", line.strip())
        if m:
            out.append("## " + m.group(2))
            continue
        m = re.match(r"^(---+)\s+(.*?)\s+\1$", line.strip())
        if m:
            out.append("### " + m.group(2))
            continue
        if line.strip().startswith("["):
            continue
        out.append(line)
    return "\n".join(out)


def make_renderer(prefix: str, rel: str, known: set[str]):
    headings: list[tuple[str, str, int]] = []
    used: set[str] = set()
    src_dir = str(Path(rel).parent)

    def resolve_link(href: str) -> str:
        if not href or href.startswith(("#", "http://", "https://", "mailto:", "data:")):
            return href
        path = unquote(href.split("#", 1)[0])
        if not path:
            return href
        if path.startswith("/"):
            candidate = path.lstrip("/")
            if not candidate.startswith("kb/") and (ROOT / "kb" / candidate).exists():
                candidate = "kb/" + candidate
        else:
            candidate = os.path.normpath(os.path.join(src_dir, path)).replace("\\", "/")
        if candidate.endswith((".md", ".txt")):
            target = "archive/" + candidate.rsplit(".", 1)[0] + ".html"
            if target in known:
                return prefix + target
            return href
        if candidate.startswith(("kb/", "docs/")) and "archive/" + candidate in known:
            return prefix + "archive/" + candidate
        return href

    def heading_open(tokens, idx, options, env):
        token = tokens[idx]
        level = int(token.tag[1])
        inline = tokens[idx + 1]
        text = inline.content.strip() if inline else ""
        base = slugify(text)
        anchor = base
        n = 2
        while anchor in used:
            anchor = f"{base}-{n}"
            n += 1
        used.add(anchor)
        headings.append((anchor, text, level))
        token.attrSet("id", anchor)
        return MD.renderer.renderToken(tokens, idx, options, env)

    def link_open(tokens, idx, options, env):
        tokens[idx].attrSet("href", resolve_link(tokens[idx].attrGet("href") or ""))
        return MD.renderer.renderToken(tokens, idx, options, env)

    renderer = MD.renderer.rules.copy()
    renderer["heading_open"] = heading_open
    renderer["link_open"] = link_open
    return renderer, headings


def page_html(title: str, rel: str, body: str, headings, core_nav: str, prefix: str, summary: str) -> str:
    toc = ""
    if headings:
        items = [f'<li><a class="toc-link" href="#{html.escape(a)}" style="padding-left:{6 + (lvl - 2) * 8}px">{html.escape(t)}</a></li>'
                 for a, t, lvl in headings if lvl <= 3]
        if items:
            toc = '<aside class="toc-rail" aria-label="On This Page"><div class="toc-title">On This Page</div><ul class="toc-list">' + "".join(items) + "</ul></aside>"

    nav = re.sub(r'(class="nav-link) active(")', r'\1\2', core_nav)
    nav = nav.replace('href="index.html"', f'href="{prefix}index.html"')
    nav = re.sub(r'href="pages/([^"]+)"', lambda m: f'href="{prefix}pages/{m.group(1)}"', nav)
    nav = re.sub(r'href="archive/', f'href="{prefix}archive/', nav)

    crumb_parts = rel.split("/")
    crumb = f'<div class="breadcrumb"><a href="{prefix}index.html">Docs</a> / <a href="{prefix}archive/index.html">Archive</a> / ' + " / ".join(html.escape(p) for p in crumb_parts) + "</div>"

    return f"""<!DOCTYPE html>
<html lang="en" class="compact-mode" data-theme="dark">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1" />
  <title>{html.escape(title)} — Ad Astra Engine Docs</title>
  <link rel="stylesheet" href="{prefix}assets/style.css" />
  <link rel="stylesheet" href="{prefix}assets/compact.css?v=2" />
  <script src="{prefix}assets/compact-init.js?v=2"></script>
  <script src="{prefix}assets/ps3-stars.js?v=2" defer></script>
</head>
<body data-base="{prefix}">
  <div class="layout">
    <aside class="sidebar">
      <div class="brand">
        <div class="brand-mark">AA</div>
        <div><div class="brand-title">AD ASTRA ENGINE</div><div class="brand-sub">Offline Docs &bull; Godot 4.8 + .NET 10</div></div>
      </div>
      <div class="search-box"><input id="astra-search-input" class="search-input" type="search" placeholder="Search all docs..." autocomplete="off" /><div id="astra-search-results" class="search-results"></div></div>
      <div class="zoom-bar"><a class="zoom-btn" href="{prefix}index.html">Core Docs</a></div>
      <nav aria-label="Documentation">{nav}</nav>
      <div class="sidebar-footer"><a class="pill-link" href="{prefix}archive/index.html">All Notes Archive</a></div>
    </aside>
    <div class="main-shell">
      <main class="main">
        {crumb}
        <div class="topbar"><span class="badge">{html.escape(group_of(rel))}</span><div class="topbar-actions"><span>{html.escape(rel)}</span></div></div>
        <h1>{html.escape(title)}</h1>
        {f'<p class="lead">{html.escape(summary)}</p>' if summary else ''}
        {body}
      </main>
      {toc}
    </div>
  </div>
  <script src="{prefix}assets/search-index.js"></script>
  <script src="{prefix}assets/archive-search-index.js"></script>
  <script src="{prefix}assets/archive-search.js"></script>
</body>
</html>
"""


def main():
    ARCHIVE.mkdir(parents=True, exist_ok=True)
    core_index = (SITE / "index.html").read_text(encoding="utf-8")
    m = re.search(r'<nav aria-label="Documentation">(.*?)</nav>', core_index, re.S)
    if not m:
        raise SystemExit("Could not find core nav in index.html")
    core_nav = m.group(1)

    sources: list[tuple[str, Path]] = []
    for name in TOP_GUIDES:
        p = ROOT / name
        if p.exists() and p.name not in ("COPYRIGHT.txt", "DONORS.md", "AUTHORS.md"):
            sources.append((name, p))
    for base in ("docs", "kb"):
        for p in sorted((ROOT / base).rglob("*.md")):
            rel = p.relative_to(ROOT).as_posix()
            if p.name == "astra-engine-all.txt":
                continue
            sources.append((rel, p))
    for p in glob.glob(str(ROOT / "**" / "README.md"), recursive=True):
        rel = Path(p).relative_to(ROOT).as_posix()
        if any(part in rel.split("/") for part in ("worktrees", ".git", "bin", ".github", "thirdparty")) or rel in TOP_GUIDES:
            continue
        sources.append((rel, Path(p)))

    # deduplicate
    seen = set()
    uniq = []
    for rel, p in sources:
        if rel in seen:
            continue
        seen.add(rel)
        uniq.append((rel, p))
    sources = sorted(uniq)

    known = {"archive/" + rel.rsplit(".", 1)[0] + ".html" for rel, _ in sources}

    search_entries = []
    records = []
    for rel, path in sources:
        raw = path.read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n")
        title = title_from_source(rel, raw)
        body_md = strip_txt_meta(raw) if rel.endswith(".txt") else raw
        # strip YAML frontmatter if present
        if body_md.startswith("---\n"):
            end = body_md.find("\n---\n", 4)
            if end != -1:
                body_md = body_md[end + 5:].lstrip("\n")
        # drop first heading when it duplicates the page H1
        first_h1 = re.match(r"^#\s+(.+?)\s*$", body_md.splitlines()[0] if body_md.splitlines() else "")
        if first_h1 and first_h1.group(1).strip(" *") == title:
            body_md = "\n".join(body_md.splitlines()[1:]).lstrip("\n")

        out_rel = "archive/" + rel.rsplit(".", 1)[0] + ".html"
        out_path = SITE / out_rel
        out_path.parent.mkdir(parents=True, exist_ok=True)
        depth = len(out_path.relative_to(ARCHIVE).parent.parts)
        prefix = "../" * (depth + 1)

        renderer, headings = make_renderer(prefix, rel, known)
        MD.renderer.rules = renderer
        body_html = MD.render(body_md)

        # plain text excerpt for search
        plain = re.sub(r"<[^>]+>", " ", body_html)
        plain = html.unescape(re.sub(r"\s+", " ", plain)).strip()
        summary = plain[:180]
        search_entries.append({
            "slug": "",
            "title": title,
            "summary": summary,
            "href": out_rel,
            "text": plain[:8000],
        })
        records.append((rel, title, out_rel, summary, group_of(rel), topic_of(rel)))
        out_path.write_text(page_html(title, rel, body_html, headings, core_nav, prefix, ""), encoding="utf-8")

    # Archive index
    topics: dict[str, list[tuple[str, str, str, str, str]]] = {}
    for rec in records:
        topics.setdefault(rec[5], []).append(rec)
    groups_html = []
    for topic in sorted(topics, key=lambda t: (0 if t in ("Guides", "Engine Docs") else 1, t)):
        items = topics[topic]
        rows = "".join(
            f'<li><a class="archive-row" href="{out_rel[len("archive/"):]}"><span class="ar-title">{html.escape(t)}</span>'
            f'<span class="ar-desc">{html.escape(sm[:120])}</span>'
            f'<span class="ar-path">{html.escape(rel)}</span></a></li>'
            for rel, t, out_rel, sm, grp, _ in sorted(items)
        )
        groups_html.append(f'<h2 class="archive-group-title" id="g-{slugify(topic)}">{html.escape(topic)} <span style="opacity:.65">({len(items)})</span></h2><ul class="archive-list">{rows}</ul>')

    index_prefix = "../"
    index_nav = re.sub(r'(class="nav-link) active(")', r'\1\2', core_nav)
    index_nav = index_nav.replace('href="index.html"', f'href="{index_prefix}index.html"')
    index_nav = re.sub(r'href="pages/([^"]+)"', lambda m: f'href="{index_prefix}pages/{m.group(1)}"', index_nav)
    index_nav = re.sub(r'href="archive/', 'href="', index_nav)
    index_nav = index_nav.replace('<details class="nav-folder">', '<details class="nav-folder" open>', 1)
    index_nav = index_nav.replace(
        f'<a class="nav-link" href="index.html#g-',
        '<a class="nav-link active" href="index.html#g-', 1
    )

    index_html = f"""<!DOCTYPE html>
<html lang="en" class="compact-mode" data-theme="dark">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1" />
  <title>All Docs Archive — Ad Astra Engine Docs</title>
  <link rel="stylesheet" href="{index_prefix}assets/style.css" />
  <link rel="stylesheet" href="{index_prefix}assets/compact.css?v=2" />
  <script src="{index_prefix}assets/compact-init.js?v=2"></script>
  <script src="{index_prefix}assets/ps3-stars.js?v=2" defer></script>
</head>
<body data-base="{index_prefix}">
  <div class="layout">
    <aside class="sidebar">
      <div class="brand">
        <div class="brand-mark">AA</div>
        <div><div class="brand-title">AD ASTRA ENGINE</div><div class="brand-sub">Offline Docs &bull; Godot 4.8 + .NET 10</div></div>
      </div>
      <div class="search-box"><input id="astra-search-input" class="search-input" type="search" placeholder="Search all docs..." autocomplete="off" /><div id="astra-search-results" class="search-results"></div></div>
      <div class="zoom-bar"><a class="zoom-btn" href="{index_prefix}index.html">Core Docs</a></div>
      <nav aria-label="Documentation">{index_nav}</nav>
    </aside>
    <div class="main-shell">
      <main class="main">
        <div class="topbar"><span class="badge">Archive</span><div class="topbar-actions"><span>Full text notes &amp; plans</span></div></div>
        <h1>All Docs Archive</h1>
        <p class="lead">Every guide, plan, research note and module README from the engine checkout, rendered as compact readable pages.</p>
        <div class="archive-summary">
          <span>{len(records)} archive pages</span>
          <span>19 core SDK pages</span>
          <span>Search works across all pages (Ctrl+K)</span>
        </div>
        {''.join(groups_html)}
      </main>
    </div>
  </div>
  <script src="{index_prefix}assets/search-index.js"></script>
  <script src="{index_prefix}assets/archive-search-index.js"></script>
  <script src="{index_prefix}assets/archive-search.js"></script>
</body>
</html>
"""
    (ARCHIVE / "index.html").write_text(index_html, encoding="utf-8")

    # extend search index non-destructively
    (ASSETS / "archive-search-index.js").write_text(
        "window.ASTRA_SEARCH_INDEX = (window.ASTRA_SEARCH_INDEX || []).concat(" +
        json.dumps(search_entries, ensure_ascii=False) + ");\n",
        encoding="utf-8",
    )
    print(f"archive_pages={len(records)} search_entries={len(search_entries)}")


if __name__ == "__main__":
    main()
