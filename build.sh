#!/bin/sh
set -eu

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
TID="0100000000001000"
PKG="$ROOT/dist"
DEST="$PKG/atmosphere/contents/$TID"

if [ -z "${DEVKITPRO:-}" ]; then
    if [ -d "/opt/devkitpro" ]; then
        DEVKITPRO="/opt/devkitpro"
        export DEVKITPRO
    else
        echo "error: DEVKITPRO is not set" >&2
        exit 1
    fi
fi

# The menu's pictures are baked with Pillow, which devkitPro's own python does not have.
# PYTHON=<path> picks another one.
ART_PY=""
for p in "${PYTHON:-python3}" python "py -3"; do
    # shellcheck disable=SC2086
    if $p -c "import PIL" >/dev/null 2>&1; then
        ART_PY=$p
        break
    fi
done
if [ -z "$ART_PY" ]; then
    echo "error: no python with Pillow found: run 'python -m pip install pillow', or set PYTHON to one that has it" >&2
    exit 1
fi

NEKOMOD="$ROOT/extern/SDL-dlink/extern/neko3d/neko3d-module"
NEKOSRC="$ROOT/extern/SDL-dlink/extern/neko3d"
FFDIR="$ROOT/extern/FFmpeg-dlink"

# newer <target> <roots...>: true when target is missing or any file under
# roots is newer. Pure mtime vs real artifacts (no state files), so slow
# no-op makes are skipped. Caveat shared with SDL's build.sh: after
# *deleting* a source, force with a clean of that module's build dir.
newer() {
    tgt=$1; shift
    [ -e "$tgt" ] || return 0
    roots=""
    for r in "$@"; do
        [ -e "$r" ] && roots="$roots $r"
    done
    [ -z "$roots" ] && return 1
    # unquoted roots: intentional word splitting into find roots
    # shellcheck disable=SC2086
    [ -n "$(find $roots -newer "$tgt" -print -quit 2>/dev/null)" ]
}

if newer "$NEKOMOD/neko3d.dnro" "$NEKOMOD/Makefile" "$NEKOMOD/stub" \
        "$NEKOSRC/source" "$NEKOSRC/include"; then
    make -C "$NEKOMOD" -j"$(nproc)"
fi
# Shared INI parser for plugins (tiny, always rebuilt).
make -C "$ROOT/lib/miniini-module" -j"$(nproc)"
# Shared JSON reads for menus and plugins (tiny, always rebuilt).
make -C "$ROOT/lib/json-module" -j"$(nproc)"
# Shared hashing for menus and plugins.
make -C "$ROOT/lib/xxhash-module" -j"$(nproc)"
# ffmpeg static archives for headers + dnro link (built once, gitignored).
if [ ! -f "$FFDIR/install/lib/libavcodec.a" ]; then
    sh "$ROOT/build-ffmpeg.sh"
fi
# ffmpeg shared module for sdmc:/lib (the loader opens it at boot).
if [ ! -d "$FFDIR/dnro" ]; then
    echo "error: $FFDIR/dnro missing; run: git submodule update --init extern/FFmpeg-dlink" >&2
    exit 1
fi
make -C "$FFDIR/dnro" -j"$(nproc)" FFPREFIX="$FFDIR/install" DLINK="$ROOT/extern/libnx-dlink"
make -C "$ROOT/menu" -j"$(nproc)"
make -C "$ROOT/menu/default_layout/layout" -j"$(nproc)"
if [ -d "$ROOT/plugins" ]; then
    for p in "$ROOT"/plugins/*/; do
        if [ -f "${p}Makefile" ]; then
            make -C "$p" -j"$(nproc)"
        fi
    done
fi

# NRO payload
if newer "$ROOT/loader/nroloader/nroloader.nsp" "$ROOT/loader/nroloader/src" \
        "$ROOT/loader/nroloader/Makefile" "$ROOT/loader/nroloader/nroloader.json"; then
    make -C "$ROOT/loader/nroloader" -j"$(nproc)"
fi
make -C "$ROOT/loader" -j"$(nproc)"
HOST_ELF="$ROOT/loader/loader.elf" sh "$ROOT/extern/SDL-dlink/build.sh"

NM="$DEVKITPRO/devkitA64/bin/aarch64-none-elf-nm"
FFDEF="$FFDIR/dnro/ffmpeg.def"

"$NM" -D -u "$ROOT/menu/menu.elf" | awk "{print \$NF}" | sort -u > "$ROOT/build.menuneed"
{ "$NM" -D --defined-only "$ROOT/loader/loader.elf" | awk "{print \$NF}"
  cat "$ROOT/extern/SDL-dlink/dnro/sdl3.def" "$NEKOMOD/neko3d.def" \
      "$ROOT/lib/miniini-module/miniini.def" "$ROOT/lib/json-module/json.def" \
      "$ROOT/lib/xxhash-module/xxhash.def" "$FFDEF"
} | tr -d '\r' | sort -u > "$ROOT/build.menuhave"
MMISSING=$(comm -23 "$ROOT/build.menuneed" "$ROOT/build.menuhave" || true)
rm -f "$ROOT/build.menuneed" "$ROOT/build.menuhave"
if [ -n "$MMISSING" ]; then
    echo "error: $ROOT/menu/menu.elf bad imports:" >&2
    echo "$MMISSING" >&2
    exit 1
fi
echo "menu import check passed"

rm -rf "$DEST"
mkdir -p "$DEST"
mkdir -p "$PKG/lib"
rm -rf "$PKG/switch"
rm -rf "$PKG/sdroot"
mkdir -p "$PKG/qlaunch-ext/plugins"
cp "$ROOT/loader/loader.nsp" "$DEST/exefs.nsp"
cp "$NEKOMOD/neko3d.dnro" "$PKG/lib/neko3d.dnro"
cp "$ROOT/extern/SDL-dlink/dist/lib/sdl3.dnro" "$PKG/lib/sdl3.dnro"
cp "$ROOT/lib/miniini-module/miniini.dnro" "$PKG/lib/miniini.dnro"
cp "$ROOT/lib/json-module/json.dnro" "$PKG/lib/json.dnro"
cp "$ROOT/lib/xxhash-module/xxhash.dnro" "$PKG/lib/xxhash.dnro"
cp "$FFDIR/dnro/ffmpeg.dnro" "$PKG/lib/ffmpeg.dnro"
mkdir -p "$PKG/qlaunch-ext/menus"
cp "$ROOT/menu/menu.dnro" "$PKG/qlaunch-ext/menus/menu.dnro"
# The menu's theme pack: the layout module, its screens, sounds, fonts and icons.
PACK="$PKG/qlaunch-ext/NekoMenu/default"
PACKSRC="$ROOT/menu/default_layout"
rm -rf "$PKG/qlaunch-ext/NekoMenu"
mkdir -p "$PACK/assets/hud"
cp "$PACKSRC/theme.ini" "$PKG/qlaunch-ext/NekoMenu/theme.ini"
cp "$PACKSRC/layout/layout.dnro" "$PACK/layout.dnro"
cp -r "$PACKSRC/assets/layouts" "$PACKSRC/assets/sfx" "$PACK/assets/"
# shellcheck disable=SC2086
$ART_PY "$PACKSRC/assets/art/build_scene.py" --out "$PACK/assets/layouts"
cp "$PACKSRC/assets/sfx.json" "$PACKSRC/assets/sfx_links.json" "$PACK/assets/"
cp "$ROOT/menu/assets/font.otf" "$ROOT/menu/assets/switch_icons.ttf" "$PACK/assets/"
cp "$ROOT"/menu/assets/hud/*.png "$PACK/assets/hud/"
for f in "$ROOT"/plugins/*/*.dnro; do
    if [ -f "$f" ]; then
        cp "$f" "$PKG/qlaunch-ext/plugins/"
    fi
done
mkdir -p "$PKG/qlaunch-ext/icons"
for f in "$ROOT"/plugins/*/icon/*.jpg; do
    if [ -f "$f" ]; then
        cp "$f" "$PKG/qlaunch-ext/icons/"
    fi
done
mkdir -p "$PKG/qlaunch-ext/bin"
cp "$ROOT/loader/nroloader/nroloader.nsp" "$PKG/qlaunch-ext/bin/"
mkdir -p "$PKG/qlaunch-ext/forwarders"
for f in "$ROOT"/plugins/ForwarderPlugin/forwarders/*.ini; do
    if [ -f "$f" ]; then
        cp "$f" "$PKG/qlaunch-ext/forwarders/"
    fi
done
mkdir -p "$PKG/qlaunch-ext/config/plugin"
cp "$ROOT/plugins/ForwarderPlugin/config/forwarder.ini" "$PKG/qlaunch-ext/config/plugin/"
echo "copy dist/lib/* -> sdmc:/lib/"
echo "copy dist/qlaunch-ext/* -> sdmc:/qlaunch-ext/"

echo "built at:"
find "$PKG" -type f | sort
