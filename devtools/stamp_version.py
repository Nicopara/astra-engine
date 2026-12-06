#!/usr/bin/env python3
"""Stamp a Valve-style version.inf manifest for Ad Astra Engine game projects.

Computes the automatic day-count build number since EpochDate (default: 2026-12-06)
and writes PatchVersion, ClientVersion, ServerVersion, EngineBuild, EpochDate,
and BuildDate to <output>/version.inf.
"""

from __future__ import annotations

import argparse
from datetime import date
from pathlib import Path

DEFAULT_EPOCH = "2026-12-06"


def compute_build_number(build_date: date, epoch_date: date) -> int:
    """Return days elapsed from epoch_date to build_date (0 on epoch_date)."""
    return (build_date - epoch_date).days


def format_version_inf(
    patch_version: str,
    client_version: str,
    server_version: str,
    engine_build: int,
    epoch_str: str,
    build_date_str: str,
    build_number: int,
) -> str:
    return (
        "# Ad Astra Engine Game Version Manifest (Valve steam.inf style)\n"
        f"PatchVersion={patch_version}\n"
        f"ClientVersion={client_version}\n"
        f"ServerVersion={server_version}\n"
        f"EngineBuild={engine_build}\n"
        f"BuildNumber={build_number}\n"
        f"EpochDate={epoch_str}\n"
        f"BuildDate={build_date_str}\n"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="Stamp version.inf for an Ad Astra game project.")
    parser.add_argument("--output", "-o", default="version.inf", help="Output version.inf path.")
    parser.add_argument("--epoch", default=DEFAULT_EPOCH, help="Epoch date YYYY-MM-DD (default: 2026-12-06).")
    parser.add_argument("--date", default=None, help="Override build date YYYY-MM-DD (default: today).")
    parser.add_argument("--patch", default=None, help="Explicit PatchVersion (default: computed BuildNumber).")
    parser.add_argument("--client", default=None, help="Explicit ClientVersion (default: PatchVersion).")
    parser.add_argument("--server", default=None, help="Explicit ServerVersion (default: PatchVersion).")
    parser.add_argument("--engine-build", type=int, default=None, help="EngineBuild integer (default: BuildNumber).")
    args = parser.parse_args()

    epoch_d = date.fromisoformat(args.epoch)
    build_d = date.fromisoformat(args.date) if args.date else date.today()
    build_num = compute_build_number(build_d, epoch_d)
    engine_build = args.engine_build if args.engine_build is not None else build_num

    patch_ver = args.patch if args.patch is not None else str(build_num)
    client_ver = args.client if args.client is not None else patch_ver
    server_ver = args.server if args.server is not None else patch_ver

    out_path = Path(args.output)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    content = format_version_inf(
        patch_version=patch_ver,
        client_version=client_ver,
        server_version=server_ver,
        engine_build=engine_build,
        epoch_str=epoch_d.isoformat(),
        build_date_str=build_d.isoformat(),
        build_number=build_num,
    )
    out_path.write_text(content, encoding="utf-8")
    print(f"Stamped {out_path} (BuildNumber={build_num}, PatchVersion={patch_ver}, EngineBuild={engine_build})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
