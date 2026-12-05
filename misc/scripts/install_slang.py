#!/usr/bin/env python3
"""Download and install the Slang Windows x64 SDK into thirdparty/slang/ and stage runtime DLLs into bin/."""

import json
import os
import platform
import shutil
import tempfile
import urllib.request
import zipfile

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEST_DIR = os.path.join(REPO_ROOT, "thirdparty", "slang")
BIN_DIR = os.path.join(REPO_ROOT, "bin")


def main() -> None:
    if platform.system() != "Windows":
        print("install_slang.py currently targets Windows x64; install libslang via your package manager or GitHub release.")
        return

    req = urllib.request.Request(
        "https://api.github.com/repos/shader-slang/slang/releases/latest",
        headers={"User-Agent": "astra-engine"},
    )
    with urllib.request.urlopen(req) as resp:
        rel = json.loads(resp.read().decode("utf-8"))

    asset = next(
        (a for a in rel.get("assets", []) if a["name"].endswith("windows-x86_64.zip") or a["name"].endswith("win64.zip")),
        None,
    )
    if not asset:
        raise RuntimeError(f"No Windows x64 zip found in Slang release {rel.get('tag_name')}")

    print(f"Downloading {asset['name']} ({rel.get('tag_name')})...")
    os.makedirs(DEST_DIR, exist_ok=True)
    os.makedirs(BIN_DIR, exist_ok=True)

    with tempfile.NamedTemporaryFile(suffix=".zip", delete=False) as tmp:
        tmp_path = tmp.name
    try:
        with urllib.request.urlopen(asset["browser_download_url"]) as r, open(tmp_path, "wb") as f:
            shutil.copyfileobj(r, f)
        with zipfile.ZipFile(tmp_path, "r") as zf:
            zf.extractall(DEST_DIR)
    finally:
        if os.path.exists(tmp_path):
            os.remove(tmp_path)

    src_bin = os.path.join(DEST_DIR, "bin")
    if os.path.isdir(src_bin):
        for name in os.listdir(src_bin):
            if name.lower().endswith(".dll"):
                shutil.copy2(os.path.join(src_bin, name), os.path.join(BIN_DIR, name))

    with zipfile.ZipFile(os.path.join(BIN_DIR, "slang-licenses.zip"), "w", zipfile.ZIP_DEFLATED) as notices:
        for name in ("LICENSE", "LICENSES", "third-party-notices"):
            source = os.path.join(DEST_DIR, name)
            if os.path.isfile(source):
                notices.write(source, name)
            elif os.path.isdir(source):
                for directory, _, filenames in os.walk(source):
                    for filename in filenames:
                        path = os.path.join(directory, filename)
                        notices.write(path, os.path.relpath(path, DEST_DIR))

    print(f"Installed Slang SDK to {DEST_DIR} and staged DLLs in {BIN_DIR}.")


if __name__ == "__main__":
    main()
