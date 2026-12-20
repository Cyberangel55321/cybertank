import gzip
import os
import re

Import("env")

PROJECT_DIR = env.subst("$PROJECT_DIR")
PIOENV = env.subst("$PIOENV")
OUT_DIR = os.path.join(PROJECT_DIR, ".pio", "generated")
OUT_H = os.path.join(OUT_DIR, "web_bundle.h")
FISH_SPRITES_H = os.path.join(PROJECT_DIR, "src", "scenes", "fish_sprites.h")
FISH_ICONS_JS = os.path.join(PROJECT_DIR, "web", "assets", "fish-icons.js")
DAWN_BASE_CSS = os.path.join(PROJECT_DIR, ".pio", "libdeps", PIOENV, "dawnui", "lib", "base.css")


def generate_fish_icons_js():
    with open(FISH_SPRITES_H, "r", encoding="utf-8") as f:
        src = f.read()

    palettes = {}
    for m in re.finditer(r"k_pal_(\w+)\[\d+\]\s*=\s*\{(.*?)\};", src, re.S):
        name = m.group(1)
        cols = []
        for cm in re.finditer(r"\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\}", m.group(2)):
            cols.append("#%02x%02x%02x" % (int(cm.group(1)), int(cm.group(2)), int(cm.group(3))))
        palettes[name] = cols

    rows_map = {}
    for m in re.finditer(r"k_rows_(\w+)\[\d+\]\s*=\s*\{(.*?)\};", src, re.S):
        name = m.group(1)
        rows = re.findall(r'"([^"]+)"', m.group(2))
        rows_map[name] = rows

    order = [
        ("clownfish", "clownfish", "clownfish"),
        ("goldfish", "goldfish", "goldfish"),
        ("betta", "betta", "betta"),
        ("blue_tang", "blue_tang", "blue_tang"),
        ("turtle", "turtle", "turtle"),
        ("jellyfish", "jellyfish", "jellyfish"),
        ("seahorse", "seahorse", "seahorse"),
        ("lobster", "lobster", "lobster"),
        ("crab", "crab", "crab"),
        ("clam", "clam", "clam_open"),
    ]

    svgs = []
    for _, pal_key, row_key in order:
        pal = palettes.get(pal_key, [])
        rows = rows_map.get(row_key, [])
        h = len(rows)
        w = len(rows[0]) if h > 0 else 16
        rects = []
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch == ".":
                    continue
                idx = ord(ch) - ord("0")
                if 0 < idx < len(pal):
                    rects.append('<rect x="%d" y="%d" width="1" height="1" fill="%s"/>' % (x, y, pal[idx]))
        svg = '<svg viewBox="0 0 %d %d" shape-rendering="crispEdges">%s</svg>' % (w, h, "".join(rects))
        svgs.append(svg)

    os.makedirs(os.path.dirname(FISH_ICONS_JS), exist_ok=True)
    js_lines = ["window.FISH_ICONS = ["]
    for s in svgs:
        js_lines.append("  '" + s.replace("'", "\\'") + "',")
    js_lines.append("];\n")
    content = "\n".join(js_lines)
    if not os.path.exists(FISH_ICONS_JS) or open(FISH_ICONS_JS, "r", encoding="utf-8").read() != content:
        with open(FISH_ICONS_JS, "w", encoding="utf-8") as f:
            f.write(content)


def c_array(name, raw_bytes):
    gz = gzip.compress(raw_bytes, compresslevel=9)
    hex_bytes = ", ".join("0x%02x" % b for b in gz)
    return (
        "static const uint8_t %s[] PROGMEM = {%s};\n"
        "static const size_t %s_len = %d;\n" % (name, hex_bytes, name, len(gz))
    )


def build_bundle():
    generate_fish_icons_js()
    assets = [
        ("web_index_html_gz", os.path.join(PROJECT_DIR, "web", "pages", "index.html")),
        ("web_index_js_gz", os.path.join(PROJECT_DIR, "web", "pages", "index.js")),
        ("web_wifi_html_gz", os.path.join(PROJECT_DIR, "web", "pages", "wifi.html")),
        ("web_wifi_js_gz", os.path.join(PROJECT_DIR, "web", "pages", "wifi.js")),
        ("web_ota_html_gz", os.path.join(PROJECT_DIR, "web", "pages", "ota.html")),
        ("web_ota_js_gz", os.path.join(PROJECT_DIR, "web", "pages", "ota.js")),
        ("web_dawn_base_css_gz", DAWN_BASE_CSS),
        ("web_app_css_gz", os.path.join(PROJECT_DIR, "web", "common", "app.css")),
        ("web_common_js_gz", os.path.join(PROJECT_DIR, "web", "common", "common.js")),
        ("web_tree_html_gz", os.path.join(PROJECT_DIR, "web", "scenes", "tree", "tree.html")),
        ("web_tree_js_gz", os.path.join(PROJECT_DIR, "web", "scenes", "tree", "tree.js")),
        ("web_fish_html_gz", os.path.join(PROJECT_DIR, "web", "scenes", "fish", "fish.html")),
        ("web_fish_js_gz", os.path.join(PROJECT_DIR, "web", "scenes", "fish", "fish.js")),
        ("web_clock_html_gz", os.path.join(PROJECT_DIR, "web", "scenes", "clock", "clock.html")),
        ("web_clock_js_gz", os.path.join(PROJECT_DIR, "web", "scenes", "clock", "clock.js")),
        ("web_custom_html_gz", os.path.join(PROJECT_DIR, "web", "scenes", "custom", "custom.html")),
        ("web_custom_js_gz", os.path.join(PROJECT_DIR, "web", "scenes", "custom", "custom.js")),
        ("web_fish_icons_js_gz", FISH_ICONS_JS),
    ]

    parts = [
        "#ifndef WEB_BUNDLE_H\n",
        "#define WEB_BUNDLE_H\n\n",
        "#include <stdint.h>\n",
        "#include <stddef.h>\n",
        "#include <pgmspace.h>\n\n",
    ]

    for sym, path in assets:
        if not os.path.exists(path):
            raise FileNotFoundError("Missing web asset: " + path)
        with open(path, "rb") as f:
            parts.append(c_array(sym, f.read()))
        parts.append("\n")

    parts.append("#endif\n")
    out_text = "".join(parts)

    os.makedirs(OUT_DIR, exist_ok=True)
    if not os.path.exists(OUT_H) or open(OUT_H, "r", encoding="utf-8").read() != out_text:
        with open(OUT_H, "w", encoding="utf-8") as f:
            f.write(out_text)


build_bundle()
env.Append(CPPPATH=[OUT_DIR])
