import hashlib
import json
import os
import re
import shutil
import subprocess
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_DIR = os.path.dirname(SCRIPT_DIR)
BOARD_CONFIG_H = os.path.join(PROJECT_DIR, "include", "board_config.h")
BUILD_BIN = os.path.join(PROJECT_DIR, ".pio", "build", "esp32-s3-devkitc-1", "firmware.bin")
OTA_DIR = os.path.abspath(os.path.join(PROJECT_DIR, "..", "cybertank-ota"))
OTA_BIN = os.path.join(OTA_DIR, "firmware.bin")
OTA_JSON = os.path.join(OTA_DIR, "version.json")
FIRMWARE_URL = "https://cyberangel55321.github.io/cybertank/firmware.bin"


def update_fw_version(version):
    with open(BOARD_CONFIG_H, "r", encoding="utf-8") as f:
        text = f.read()
    new_text, n = re.subn(
        r'(#define\s+FW_VERSION\s+)"[^"]*"',
        r'\1"%s"' % version,
        text,
        count=1,
    )
    if n != 1:
        raise RuntimeError("Failed to find FW_VERSION macro in board_config.h")
    with open(BOARD_CONFIG_H, "w", encoding="utf-8", newline="\n") as f:
        f.write(new_text)


def calc_md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def run_build():
    pio = os.path.join(os.path.expanduser("~"), ".platformio", "penv", "Scripts", "pio.exe")
    if not os.path.exists(pio):
        pio = "pio"
    cmd = [pio, "run", "-d", PROJECT_DIR]
    print("[S6.3] Running:", " ".join(cmd))
    res = subprocess.run(cmd)
    if res.returncode != 0:
        raise RuntimeError("pio run failed with code %d" % res.returncode)


def main():
    if len(sys.argv) < 2:
        print("Usage: python scripts/publish_ota.py <version> [notes]")
        print('Example: python scripts/publish_ota.py 1.0.3 "OTA online update"')
        sys.exit(1)

    version = sys.argv[1].strip().lstrip("vV")
    notes = sys.argv[2].strip() if len(sys.argv) >= 3 else ""

    if not re.match(r"^\d+\.\d+\.\d+$", version):
        print("[ERR] Version must follow X.Y.Z format, e.g. 1.0.3")
        sys.exit(1)

    if not os.path.isdir(OTA_DIR):
        print("[ERR] OTA worktree not found:", OTA_DIR)
        sys.exit(1)

    print("[S6.3] Updating FW_VERSION -> %s" % version)
    update_fw_version(version)

    run_build()

    if not os.path.exists(BUILD_BIN):
        raise RuntimeError("Built firmware not found: " + BUILD_BIN)

    shutil.copy2(BUILD_BIN, OTA_BIN)
    md5_hex = calc_md5(OTA_BIN)
    size_bytes = os.path.getsize(OTA_BIN)

    manifest = {
        "version": version,
        "url": FIRMWARE_URL,
        "md5": md5_hex,
    }
    if notes:
        manifest["notes"] = notes

    with open(OTA_JSON, "w", encoding="utf-8", newline="\n") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
        f.write("\n")

    print("\n[S6.3] OTA release package ready!")
    print("  Version : v%s" % version)
    print("  Size    : %d bytes" % size_bytes)
    print("  MD5     : %s" % md5_hex)
    print("  Target  : %s" % OTA_DIR)
    print("\nNext step (push gh-pages):")
    print('  git -C "%s" add firmware.bin version.json' % OTA_DIR)
    print('  git -C "%s" commit -m "release(ota): 发布 v%s 固件"' % (OTA_DIR, version))
    print('  git -C "%s" push origin gh-pages' % OTA_DIR)


if __name__ == "__main__":
    main()
