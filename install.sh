#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
# LG Cast – Installation für den aktuellen Benutzer (~/.local), kein root nötig.
# Arbeitet in zwei Arten: im Quellcode-Ordner wird gebaut, im Release-Paket (Ordner bin/ mit fertigen
# Programmen, kein CMakeLists.txt) werden nur die fertigen Programme installiert.
#
#   ./install.sh                 (bauen,) installieren, Autostart einrichten, App im Tray starten
#   ./install.sh --no-autostart  ohne Autostart
#   ./install.sh --uninstall     alles wieder entfernen
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"

PREFIX="${PREFIX:-$HOME/.local}"
BIN="$PREFIX/bin"
APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
ICONS="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/scalable/apps"
AUTOSTART="${XDG_CONFIG_HOME:-$HOME/.config}/autostart/lgcast-gui.desktop"

MIME="image/jpeg;image/png;image/webp;image/avif;image/gif;image/bmp;image/tiff;image/heif;image/heic;\
video/mp4;video/mpeg;video/x-msvideo;video/avi;video/msvideo;video/x-matroska;video/webm;video/quicktime;\
video/mp2t;video/x-ms-wmv;video/x-flv;video/3gpp;video/x-m4v;\
audio/mpeg;audio/mp3;audio/x-wav;audio/wav;audio/vnd.wave;audio/flac;audio/x-flac;audio/ogg;audio/mp4;audio/aac;audio/x-m4a;\
inode/directory;"

refresh() {
    command -v update-desktop-database >/dev/null && update-desktop-database -q "$APPS" || true
    command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t -f "$(dirname "$(dirname "$ICONS")")" 2>/dev/null || true
}

if [[ "${1:-}" == "--uninstall" ]]; then
    pkill -x lgcast-gui 2>/dev/null || true
    rm -f "$BIN/lgcast" "$BIN"/lgcast-* "$APPS/lgcast-gui.desktop" "$APPS/lgcast-play.desktop" \
          "$ICONS/lgcast.svg" "$AUTOSTART"
    rm -rf "${PREFIX:?}/lib/lgcast"   # shipped plugins (own plugins in ~/.local/share/lgcast/plugins stay)
    rm -rf "${PREFIX:?}/share/lgcast/language"   # shipped translations (own ones in ~/.local/share/lgcast/language stay)
    refresh
    echo "LG Cast entfernt. (Einstellungen: ~/.config/lgcast, Cache: ~/.cache/lgcast, eigene Plugins: ~/.local/share/lgcast/plugins)"
    exit 0
fi

if [[ -x bin/lgcast-gui && ! -f CMakeLists.txt ]]; then
    # --- Release-Paket: fertige Programme installieren ---
    missing=()
    for c in ffmpeg ffprobe; do command -v "$c" >/dev/null || missing+=("$c"); done
    if ldd bin/* 2>/dev/null | grep -q "not found"; then
        echo "Diesen Programmen fehlen Bibliotheken:"
        ldd bin/* 2>/dev/null | grep "not found" | sort -u | sed 's/^/  /'
        missing+=("libqt6widgets6 libqt6network6 libqt6dbus6 libpipewire-0.3-0")
    fi
    if ((${#missing[@]})); then
        echo "Fehlende Pakete: ${missing[*]}"
        echo "Installieren mit:  sudo apt install ffmpeg libqt6widgets6 libqt6network6 libqt6dbus6 libpipewire-0.3-0"
        exit 1
    fi
    mkdir -p "$BIN"
    for f in bin/*; do install -m 755 "$f" "$BIN/"; done
    # translations (language/<code>.json + flags): replaced as a whole
    if [[ -d share/lgcast/language ]]; then
        rm -rf "${PREFIX:?}/share/lgcast/language"
        mkdir -p "$PREFIX/share/lgcast/language"
        for f in share/lgcast/language/*; do install -m 644 "$f" "$PREFIX/share/lgcast/language/"; done
    fi
    # shipped plugins: replaced as a whole (old ones that are no longer shipped disappear)
    if [[ -d lib/lgcast/plugins ]]; then
        rm -rf "${PREFIX:?}/lib/lgcast/plugins"
        mkdir -p "$PREFIX/lib/lgcast/plugins"
        for f in lib/lgcast/plugins/*; do install -m 755 "$f" "$PREFIX/lib/lgcast/plugins/"; done
    fi
else
    # --- Quellcode: bauen und installieren ---
    missing=()
    for c in cmake g++ ffmpeg ffprobe; do command -v "$c" >/dev/null || missing+=("$c"); done
    dpkg -s qt6-base-dev >/dev/null 2>&1 || missing+=("qt6-base-dev")
    if ((${#missing[@]})); then
        echo "Fehlende Pakete: ${missing[*]}"
        echo "Installieren mit:  sudo apt install cmake g++ ffmpeg qt6-base-dev"
        exit 1
    fi
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" >/dev/null
    cmake --build build -j"$(nproc)"
    cmake --install build >/dev/null
fi

mkdir -p "$APPS" "$ICONS"
install -m 644 assets/lgcast.svg "$ICONS/lgcast.svg"

cat >"$APPS/lgcast-gui.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=LG Cast
GenericName=Medien auf den Fernseher streamen
Comment=Bilder, Videos und Musik auf den LG-Fernseher streamen
Exec=$BIN/lgcast-gui %F
Icon=lgcast
Terminal=false
Categories=AudioVideo;Video;Player;
Keywords=DLNA;TV;Fernseher;Stream;Cast;
StartupWMClass=lgcast-gui
EOF

cat >"$APPS/lgcast-play.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Auf LG wiedergeben
Comment=Auf dem LG-Fernseher abspielen
Exec=$BIN/lgcast-gui --play %F
Icon=lgcast
Terminal=false
MimeType=$MIME
Categories=AudioVideo;
StartupWMClass=lgcast-gui
EOF

if [[ "${1:-}" != "--no-autostart" ]]; then
    mkdir -p "$(dirname "$AUTOSTART")"
    cat >"$AUTOSTART" <<EOF
[Desktop Entry]
Type=Application
Name=LG Cast
Comment=Medien auf den LG-Fernseher streamen
Exec=$BIN/lgcast-gui --minimized
Icon=lgcast
Terminal=false
X-GNOME-Autostart-enabled=true
EOF
fi
refresh

# restart a running instance so the new version is used
if pgrep -x lgcast-gui >/dev/null; then pkill -x lgcast-gui; sleep 1; fi
nohup "$BIN/lgcast-gui" --minimized >/dev/null 2>&1 &
disown

echo "LG Cast installiert:"
echo "  App:         $BIN/lgcast-gui  (läuft jetzt im Tray)"
echo "  Kommandozeile: $BIN/lgcast"
echo "  Dateimanager:  Rechtsklick → Öffnen mit → „Auf LG wiedergeben“"
[[ "${1:-}" != "--no-autostart" ]] && echo "  Autostart:     $AUTOSTART"
exit 0
