"""Audit declared Ad Astra C ABI functions against a Windows PE executable.

The console binaries are launchers and intentionally have no application exports.
Always pass the main editor/export executable.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import struct
import sys
from typing import Iterable


ABI_DECLARATION = re.compile(
    r"\b(?:ASTRA_[A-Z0-9_]+_(?:API|EXPORT)|ARCH_ABI_EXPORT)\b[^;{}]*?\b(astra_[a-z0-9_]+)\s*\(",
    re.DOTALL,
)


def declared_exports(root: Path) -> dict[str, list[str]]:
    root = root.resolve()
    declarations: dict[str, list[str]] = {}
    for header in sorted((root / "modules").glob("*/*_abi.h")):
        module = header.parent.name
        names = ABI_DECLARATION.findall(header.read_text(encoding="utf-8"))
        if names:
            declarations[module] = sorted(set(declarations.get(module, [])) | set(names))
    return declarations


def pe_export_names(executable: Path) -> list[str]:
    data = executable.read_bytes()
    if data[:2] != b"MZ":
        raise ValueError(f"Not a PE executable: {executable}")

    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe_offset : pe_offset + 4] != b"PE\0\0":
        raise ValueError(f"Invalid PE signature: {executable}")

    section_count = struct.unpack_from("<H", data, pe_offset + 6)[0]
    optional_size = struct.unpack_from("<H", data, pe_offset + 20)[0]
    optional_offset = pe_offset + 24
    magic = struct.unpack_from("<H", data, optional_offset)[0]
    if magic == 0x20B:  # PE32+
        export_directory_offset = optional_offset + 112
    elif magic == 0x10B:  # PE32
        export_directory_offset = optional_offset + 96
    else:
        raise ValueError(f"Unsupported PE optional-header magic: {magic:#x}")

    export_rva, _export_size = struct.unpack_from("<II", data, export_directory_offset)
    if not export_rva:
        return []

    section_table = optional_offset + optional_size
    sections: list[tuple[int, int, int]] = []
    for index in range(section_count):
        offset = section_table + index * 40
        virtual_size, virtual_address = struct.unpack_from("<II", data, offset + 8)
        raw_size, raw_address = struct.unpack_from("<II", data, offset + 16)
        if virtual_size == 0:
            virtual_size = raw_size
        sections.append((virtual_address, virtual_size, raw_address))

    def rva_to_offset(rva: int) -> int:
        for virtual_address, virtual_size, raw_address in sections:
            if virtual_address <= rva < virtual_address + virtual_size:
                return raw_address + rva - virtual_address
        raise ValueError(f"RVA {rva:#x} is outside the executable's sections")

    export_offset = rva_to_offset(export_rva)
    _function_count, name_count = struct.unpack_from("<II", data, export_offset + 20)
    _address_of_functions, address_of_names = struct.unpack_from("<II", data, export_offset + 28)

    names: list[str] = []
    for index in range(name_count):
        name_rva = struct.unpack_from("<I", data, rva_to_offset(address_of_names + index * 4))[0]
        name_offset = rva_to_offset(name_rva)
        end = data.find(b"\0", name_offset)
        if end < 0:
            raise ValueError(f"Unterminated export name at offset {name_offset}")
        names.append(data[name_offset:end].decode("ascii"))
    return names


def diff_exports(expected: dict[str, Iterable[str]], actual: Iterable[str]) -> dict:
    expected_sets = {module: set(names) for module, names in expected.items()}
    actual_names = set(actual)
    all_expected = set().union(*expected_sets.values()) if expected_sets else set()

    missing = {
        module: sorted(names - actual_names)
        for module, names in expected_sets.items()
        if names - actual_names
    }
    unexpected = sorted(
        name
        for name in actual_names - all_expected
        if name.startswith(("astra_", "arch_"))
    )
    return {
        "missing": missing,
        "unexpected": unexpected,
        "found": len(all_expected & actual_names),
        "expected": len(all_expected),
    }


def validate_executable(executable: Path) -> Path:
    if executable.name.endswith(".console.exe"):
        raise ValueError("Choose the main executable, not a .console.exe launcher stub")
    return executable


def _write_expected(path: Path, declarations: dict[str, list[str]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    rows = [f"{module}|{name}\n" for module, names in declarations.items() for name in names]
    path.write_text("".join(rows), encoding="ascii")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument(
        "--executable",
        type=Path,
        help="Defaults to <root>/bin/godot.windows.editor.x86_64.mono.exe",
    )
    parser.add_argument("--json-out", type=Path)
    parser.add_argument("--write-expected", type=Path)
    args = parser.parse_args(argv)

    root = args.root.resolve()
    executable = args.executable or (
        root / "bin" / "godot.windows.editor.x86_64.mono.exe"
    )
    executable = validate_executable(executable)
    if not executable.is_file():
        parser.error(f"Executable not found: {executable}")

    declarations = declared_exports(root)
    if not declarations:
        parser.error("No ABI declarations found under modules/*/*_abi.h")
    if args.write_expected:
        _write_expected(args.write_expected, declarations)

    result = diff_exports(declarations, pe_export_names(executable))
    for module in sorted(declarations):
        expected_count = len(declarations[module])
        missing = result["missing"].get(module, [])
        print(f"ABI_EXPORT_AUDIT|{module}|{expected_count - len(missing)}/{expected_count}")
        for name in missing:
            print(f"  MISSING: {name}")
    for name in result["unexpected"]:
        print(f"  UNEXPECTED: {name}")
    print(
        f"ABI_EXPORT_AUDIT|TOTAL|{result['found']}/{result['expected']}|"
        f"missing={sum(map(len, result['missing'].values()))}|"
        f"unexpected={len(result['unexpected'])}"
    )

    if args.json_out:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps(result, indent=2), encoding="utf-8")
    return 0 if not result["missing"] and not result["unexpected"] else 1


if __name__ == "__main__":
    sys.exit(main())
