"""Audit native layout guards for every struct declared in an ABI header."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import sys


STRUCT_DECLARATION = re.compile(r"\bstruct\s+([A-Za-z_]\w*)\s*\{")
NATIVE_GUARD = re.compile(
    r"static_assert\s*\(\s*sizeof\s*\(\s*([A-Za-z_]\w*)\s*\)\s*==\s*(\d+)\s*[,)]"
)


def declared_structs(root: Path) -> dict[str, str]:
    declarations: dict[str, str] = {}
    for header in sorted((root / "modules").glob("*/*_abi.h")):
        for name in STRUCT_DECLARATION.findall(header.read_text(encoding="utf-8")):
            declarations[name] = header.parent.name
    return declarations


def native_guards(root: Path) -> dict[str, int]:
    path = root / "modules" / "astra_core" / "astra_abi_layout_guards.cpp"
    if not path.is_file():
        return {}
    return {name: int(size) for name, size in NATIVE_GUARD.findall(path.read_text(encoding="utf-8"))}


def size_manifest(root: Path) -> dict[str, int]:
    path = root / "devtools" / "test" / "astra_abi_layout_sizes.json"
    return {name: int(size) for name, size in json.loads(path.read_text(encoding="utf-8")).items()}


def managed_mirrors(root: Path) -> dict[str, dict]:
    path = root / "devtools" / "test" / "astra_abi_managed_mirrors.json"
    rows = json.loads(path.read_text(encoding="utf-8"))
    return {row["native"]: row for row in rows}


def source_managed_names(root: Path) -> set[str]:
    names: set[str] = set()
    for path in (root / "modules").glob("*/managed/**/*.cs"):
        if any(part in {"bin", "obj", ".godot"} for part in path.parts):
            continue
        names.update(STRUCT_DECLARATION.findall(path.read_text(encoding="utf-8", errors="ignore")))
    return names


def audit(root: Path) -> dict:
    declarations = declared_structs(root)
    manifest = size_manifest(root)
    guards = native_guards(root)
    managed = managed_mirrors(root)
    source_names = source_managed_names(root)

    return {
        "missing_native": {name: module for name, module in declarations.items() if name not in guards},
        "wrong_native_size": {
            name: {"expected": expected, "actual": guards[name]}
            for name, expected in manifest.items()
            if name in guards and guards[name] != expected
        },
        "missing_manifest": {name: module for name, module in declarations.items() if name not in manifest},
        "unexpected_manifest": {name: size for name, size in manifest.items() if name not in declarations},
        "missing_managed": {
            name: declarations[name]
            for name in declarations
            if name in source_names and name not in managed
        },
        "wrong_managed_size": {
            name: {"expected": manifest.get(name), "actual": row["size"]}
            for name, row in managed.items()
            if manifest.get(name) != row["size"]
        },
        "unexpected_managed": {
            name: row for name, row in managed.items() if name not in declarations
        },
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    args = parser.parse_args(argv)
    result = audit(args.root.resolve())
    failed = any(result.values())
    print(
        "ABI_LAYOUT_AUDIT|"
        f"structs={len(declared_structs(args.root.resolve()))}|"
        f"missing_native={len(result['missing_native'])}|"
        f"wrong_native_size={len(result['wrong_native_size'])}|"
        f"missing_manifest={len(result['missing_manifest'])}|"
        f"unexpected_manifest={len(result['unexpected_manifest'])}|"
        f"missing_managed={len(result['missing_managed'])}|"
        f"wrong_managed_size={len(result['wrong_managed_size'])}|"
        f"unexpected_managed={len(result['unexpected_managed'])}"
    )
    for key, values in result.items():
        for name, detail in values.items():
            print(f"  {key}: {name} {detail}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
