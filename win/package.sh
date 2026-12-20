#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
# VisualTV for Windows – cross-build on Linux and put together a ready-to-run folder + ZIP.
#
#   win/package.sh            → dist/VisualTV-<version>-windows-x64/ and dist/VisualTV-<version>-windows-x64.zip
#
# Needs (see INSTALL.md › "Windows-Paket bauen"): mingw-w64 (posix), the Linux Qt 6 of the same version,
# Qt for Windows (MinGW) and the Windows build of adb in $VISUALTV_WINTC
# (default ~/.local/share/lgcast-wintc: qt/<ver>/mingw_64, dl-adb/platform-tools).
# FFmpeg is NOT shipped: the app sets it up on first start (download after accepting its licence).
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."

TC="${VISUALTV_WINTC:-$HOME/.local/share/lgcast-wintc}"
QTVER="$(qmake6 -query QT_VERSION 2>/dev/null || /usr/lib/qt6/bin/qmake -query QT_VERSION)"
Q="$TC/qt/$QTVER/mingw_64"
ADB="$TC/dl-adb/platform-tools"
VERSION="$(sed -n 's/^project(visualtv VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
NAME="VisualTV-$VERSION-windows-x64"
OUT="$PWD/dist/$NAME"
# code signing (optional): own certificate, see INSTALL.md › "Signieren"
SIGN_DIR="${VISUALTV_SIGN_DIR:-$HOME/.config/lgcast-signing}"
SIGN_KEY="$SIGN_DIR/blackpro-codesign.key"
SIGN_CRT="$SIGN_DIR/blackpro-codesign.crt"

for need in "$Q/bin/Qt6Core.dll" "$ADB/adb.exe"; do
    [[ -e "$need" ]] || { echo "fehlt: $need  (siehe INSTALL.md)" >&2; exit 1; }
done

echo "== bauen"
cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DVISUALTV_WIN_QT="$Q" >/dev/null
cmake --build build-win -j"$(nproc)" >/dev/null

echo "== zusammenstellen: $OUT"
rm -rf "$OUT"
mkdir -p "$OUT"/{platforms,styles,imageformats,tls,licenses}
cmake --install build-win --prefix "$OUT" >/dev/null   # every program CMake installs (also future ones)
x86_64-w64-mingw32-strip "$OUT"/*.exe
x86_64-w64-mingw32-strip --strip-unneeded "$OUT"/plugins/*.dll 2>/dev/null || true
cp -r sdk "$OUT/sdk"   # plugin interface + guide for writing own plugins
cp docs/PLUGINS.md "$OUT/sdk/" 2>/dev/null || true
# Qt + its MinGW runtime (the Qt DLLs were built against these)
for d in Qt6Core Qt6Gui Qt6Widgets Qt6Network Qt6Svg libgcc_s_seh-1 libstdc++-6 libwinpthread-1; do cp "$Q/bin/$d.dll" "$OUT/"; done
cp "$Q/plugins/platforms/qwindows.dll" "$OUT/platforms/"
cp "$Q/plugins/styles/qwindowsvistastyle.dll" "$OUT/styles/"
cp "$Q/plugins/imageformats/"{qjpeg,qgif,qico,qsvg}.dll "$OUT/imageformats/"
cp "$Q/plugins/tls/qschannelbackend.dll" "$OUT/tls/"   # HTTPS via Windows' own TLS (radio list, lyrics)
# helper: adb (Fire TV). FFmpeg is set up by the app itself on first start.
cp "$ADB/adb.exe" "$ADB/AdbWinApi.dll" "$ADB/AdbWinUsbApi.dll" "$OUT/"
# licenses
cp "$ADB/NOTICE.txt" "$OUT/licenses/adb-NOTICE.txt" 2>/dev/null || true
# Qt is LGPL v3 (which builds on the GPL v3 text): both licence texts must travel with the Qt DLLs
cp /usr/share/common-licenses/LGPL-3 "$OUT/licenses/Qt-LGPL-3.0.txt"
cp /usr/share/common-licenses/GPL-3 "$OUT/licenses/GPL-3.0.txt"
QTMM="${QTVER%.*}"
cat > "$OUT/licenses/README.txt" <<TXT
VisualTV selbst steht unter der Apache License 2.0 (LICENSE.txt, NOTICE.txt im Programmordner).

VisualTV bündelt:
- Qt $QTVER (LGPL v3 – Qt-LGPL-3.0.txt, GPL-3.0.txt) als unveränderte DLLs, dynamisch eingebunden; sie lassen sich
  gegen eigene Qt-Builds derselben Version austauschen. Quellcode: https://download.qt.io/archive/qt/$QTMM/$QTVER/single/
- Die MinGW-Laufzeit von GCC (libgcc_s_seh-1.dll, libstdc++-6.dll, libwinpthread-1.dll; GPL mit GCC Runtime
  Library Exception bzw. MIT/BSD) – nötig für die Qt-DLLs.

Nicht enthalten: FFmpeg. VisualTV bietet beim ersten Start an, es herunterzuladen (aktueller GPL-Build von
https://github.com/BtbN/FFmpeg-Builds, nach Zustimmung zur GPL v3) und nach %LOCALAPPDATA%\visualtv\ffmpeg\bin
einzurichten; die Lizenz des Builds liegt dann daneben.
- adb aus den Android SDK Platform-Tools (Apache 2.0 / siehe adb-NOTICE.txt).
TXT
# signing: everything without a signature yet (Qt and adb already carry The Qt Company's / Google's)
if [[ -f "$SIGN_KEY" && -f "$SIGN_CRT" ]] && command -v osslsigncode >/dev/null; then
    echo "== signieren"
    n=0
    while IFS= read -r -d '' f; do
        v="$(osslsigncode verify -in "$f" 2>&1 || true)"   # (not piped into grep -q: pipefail + SIGPIPE)
        [[ "$v" == *"No signature found"* ]] || continue
        args=(sign -h sha256 -certs "$SIGN_CRT" -key "$SIGN_KEY" -n "VisualTV" -i "http://blackpro.de" -in "$f" -out "$f.signed")
        # timestamp: the signature stays valid after the certificate expires (offline: without)
        osslsigncode "${args[@]}" -ts http://timestamp.digicert.com >/dev/null 2>&1 || osslsigncode "${args[@]}" >/dev/null
        mv "$f.signed" "$f"
        n=$((n + 1))
    done < <(find "$OUT" \( -iname '*.exe' -o -iname '*.dll' \) -print0)
    echo "   $n Dateien signiert"
    mkdir -p "$OUT/zertifikat"
    openssl x509 -in "$SIGN_CRT" -outform DER -out "$OUT/zertifikat/BlackPro-Codesignatur.cer"
    cp win/zertifikat-installieren.cmd "$OUT/zertifikat/"
    sed -i 's/\r*$/\r/' "$OUT/zertifikat/zertifikat-installieren.cmd"   # Windows line endings
else
    echo "== nicht signiert (kein Zertifikat in $SIGN_DIR oder osslsigncode fehlt)"
fi
cp README.md "$OUT/LIESMICH.md"
cp LICENSE "$OUT/LICENSE.txt"
cp NOTICE "$OUT/NOTICE.txt"
[[ -f INSTALL.md ]] && cp INSTALL.md "$OUT/INSTALL.md"
mkdir -p "$OUT/handbuch"
cp -r handbuch/README.md handbuch/bilder "$OUT/handbuch/"
python3 handbuch/make_html.py "$OUT/handbuch/Handbuch.html" || echo "== Handbuch.html fehlt (sudo apt install python3-markdown)" >&2
sed -i 's#\.\./README\.md#../LIESMICH.md#g' "$OUT"/handbuch/README.md "$OUT"/handbuch/Handbuch.html 2>/dev/null || true   # its name here
# install without admin rights: copy to %LOCALAPPDATA%\Programs, shortcuts, start (then the app sets up FFmpeg)
cp win/installieren.cmd win/deinstallieren.cmd "$OUT/"
printf '\xef\xbb\xbf' > "$OUT/install.ps1"   # UTF-8 BOM: Windows PowerShell 5 reads umlauts correctly
cat win/install.ps1 >> "$OUT/install.ps1"
sed -i 's/\r*$/\r/' "$OUT/installieren.cmd" "$OUT/deinstallieren.cmd" "$OUT/install.ps1"   # Windows line endings

echo "== ZIP"
rm -f "dist/$NAME.zip"
(cd dist && python3 -I -c "import shutil,sys; shutil.make_archive(sys.argv[1], 'zip', '.', sys.argv[1])" "$NAME")
du -sh "$OUT" "dist/$NAME.zip"
