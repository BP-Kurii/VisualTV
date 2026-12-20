#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
# VisualTV – Release-Pakete bauen. Ergebnis in dist/:
#
#   VisualTV-<version>-source.zip        Quellcode (ohne Build-Ordner)
#   VisualTV-<version>-linux-x64.zip     fertige Linux-Programme + install.sh
#   VisualTV-<version>-windows-x64.zip   fertige Windows-Programme + Qt, ffmpeg, adb (entpacken, visualtv-gui.exe starten)
#
#   ./release.sh                  alle drei
#   ./release.sh source linux     nur die genannten (source | linux | windows)
#
# Welche Programme in die Pakete kommen, steht in CMakeLists.txt (install(TARGETS …)) – neue Programme
# landen automatisch mit drin. Windows braucht die Toolchain aus INSTALL.md › „Windows-Paket bauen“.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"

VERSION="$(sed -n 's/^project(visualtv VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
ARCH="$(uname -m)"; [[ "$ARCH" == x86_64 ]] && ARCH=x64
DIST="$PWD/dist"
WHAT=("$@"); ((${#WHAT[@]})) || WHAT=(source linux windows)
mkdir -p "$DIST"
made=()

zipdir() {  # zipdir <parent> <folder> <zipfile> – keeps executable bits and symlinks
    rm -f "$3"
    (cd "$1" && zip -qry "$3" "$2")
}

for w in "${WHAT[@]}"; do
    case "$w" in
    source)
        name="VisualTV-$VERSION-source"
        echo "== Quellcode → $name.zip"
        stage="$(mktemp -d)"
        mkdir "$stage/$name"
        # everything except build output, packages, editor/tool clutter and secrets (passwords, keys, tokens)
        tar --exclude='./build' --exclude='./build-*' --exclude='./dist' --exclude='./.git' --exclude='./.cache' \
            --exclude='*.user' --exclude='__pycache__' --exclude='*.o' --exclude='*.obj' --exclude='./assets' --exclude='./assets-test' \
            --exclude='sudo.txt' --exclude='*.key' --exclude='*.pfx' --exclude='*.p12' --exclude='*.token' --exclude='.env' \
            --exclude='./CLAUDE.md' --exclude='./TODO.md' --exclude='./.claude' \
            -cf - . | tar -xf - -C "$stage/$name"
        # only the app's own icons/graphics go in (test media live in assets-test/, excluded above)
        mkdir -p "$stage/$name/assets"
        find assets -maxdepth 1 -type f \( -iname '*.svg' -o -iname '*.ico' -o -iname '*.png' \) -exec cp {} "$stage/$name/assets/" \;
        zipdir "$stage" "$name" "$DIST/$name.zip"
        rm -rf "$stage"
        made+=("$DIST/$name.zip")
        ;;
    linux)
        name="VisualTV-$VERSION-linux-$ARCH"
        echo "== Linux → $name.zip"
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null
        cmake --build build -j"$(nproc)" >/dev/null
        stage="$(mktemp -d)"
        cmake --install build --prefix "$stage/$name" >/dev/null   # → bin/ (every installed program)
        strip "$stage/$name"/bin/* 2>/dev/null || true
        strip --strip-unneeded "$stage/$name"/lib/visualtv/plugins/* 2>/dev/null || true
        cp -r sdk "$stage/$name/sdk"   # plugin interface + guide for writing own plugins
        cp docs/PLUGINS.md "$stage/$name/sdk/" 2>/dev/null || true
        mkdir -p "$stage/$name/assets"
        cp install.sh "$stage/$name/"
        cp assets/visualtv.svg "$stage/$name/assets/"
        cp README.md INSTALL.md LICENSE NOTICE "$stage/$name/"
        cp -r extras "$stage/$name/"
        mkdir -p "$stage/$name/handbuch"
        cp -r handbuch/README.md handbuch/bilder "$stage/$name/handbuch/"
        python3 handbuch/make_html.py "$stage/$name/handbuch/Handbuch.html" || echo "   (Handbuch.html fehlt: sudo apt install python3-markdown)"
        zipdir "$stage" "$name" "$DIST/$name.zip"
        rm -rf "$stage"
        made+=("$DIST/$name.zip")
        ;;
    windows)
        echo "== Windows → VisualTV-$VERSION-windows-x64.zip"
        win/package.sh >/dev/null
        rm -rf "$DIST/VisualTV-$VERSION-windows-x64"   # the unpacked folder is only an intermediate step
        made+=("$DIST/VisualTV-$VERSION-windows-x64.zip")
        ;;
    *)
        echo "unbekannt: $w (source | linux | windows)" >&2
        exit 2
        ;;
    esac
done

echo
for f in "${made[@]}"; do printf '  %-8s %s\n' "$(du -h "$f" | cut -f1)" "$f"; done
