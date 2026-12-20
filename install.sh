#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
# VisualTV – Installation für den aktuellen Benutzer (~/.local), kein root nötig.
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
AUTOSTART="${XDG_CONFIG_HOME:-$HOME/.config}/autostart/visualtv-gui.desktop"

MIME="image/jpeg;image/png;image/webp;image/avif;image/gif;image/bmp;image/tiff;image/heif;image/heic;\
video/mp4;video/mpeg;video/x-msvideo;video/avi;video/msvideo;video/x-matroska;video/webm;video/quicktime;\
video/mp2t;video/x-ms-wmv;video/x-flv;video/3gpp;video/x-m4v;\
audio/mpeg;audio/mp3;audio/x-wav;audio/wav;audio/vnd.wave;audio/flac;audio/x-flac;audio/ogg;audio/mp4;audio/aac;audio/x-m4a;\
inode/directory;"

refresh() {
    command -v update-desktop-database >/dev/null && update-desktop-database -q "$APPS" || true
    command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -q -t -f "$(dirname "$(dirname "$ICONS")")" 2>/dev/null || true
}

# the app was called "LG Cast" before (programs lgcast*): remove what that installed – settings, cache and own
# plugins move over to the visualtv folders by themselves when the new version starts
remove_old_name() {
    pkill -x lgcast-gui 2>/dev/null || true
    rm -f "$BIN/lgcast" "$BIN"/lgcast-* "$APPS/lgcast-gui.desktop" "$APPS/lgcast-play.desktop" "$ICONS/lgcast.svg" \
          "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/lgcast-gui.desktop"
    rm -rf "${PREFIX:?}/lib/lgcast" "${PREFIX:?}/share/lgcast/language"
    rmdir "${PREFIX:?}/share/lgcast" 2>/dev/null || true
}

if [[ "${1:-}" == "--uninstall" ]]; then
    remove_old_name
    pkill -x visualtv-gui 2>/dev/null || true
    rm -f "$BIN/visualtv" "$BIN"/visualtv-* "$APPS/visualtv-gui.desktop" "$APPS/visualtv-play.desktop" \
          "$ICONS/visualtv.svg" "$AUTOSTART"
    rm -rf "${PREFIX:?}/lib/visualtv"   # shipped plugins (own plugins in ~/.local/share/visualtv/plugins stay)
    rm -rf "${PREFIX:?}/share/visualtv/language"   # shipped translations (own ones in ~/.local/share/visualtv/language stay)
    refresh
    echo "VisualTV entfernt. (Einstellungen: ~/.config/visualtv, Cache: ~/.cache/visualtv, eigene Plugins: ~/.local/share/visualtv/plugins)"
    exit 0
fi

if [[ -x bin/visualtv-gui && ! -f CMakeLists.txt ]]; then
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
    if [[ -d share/visualtv/language ]]; then
        rm -rf "${PREFIX:?}/share/visualtv/language"
        mkdir -p "$PREFIX/share/visualtv/language"
        for f in share/visualtv/language/*; do install -m 644 "$f" "$PREFIX/share/visualtv/language/"; done
    fi
    # shipped plugins: replaced as a whole (old ones that are no longer shipped disappear)
    if [[ -d lib/visualtv/plugins ]]; then
        rm -rf "${PREFIX:?}/lib/visualtv/plugins"
        mkdir -p "$PREFIX/lib/visualtv/plugins"
        for f in lib/visualtv/plugins/*; do install -m 755 "$f" "$PREFIX/lib/visualtv/plugins/"; done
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

remove_old_name
mkdir -p "$APPS" "$ICONS"
install -m 644 assets/visualtv.svg "$ICONS/visualtv.svg"

cat >"$APPS/visualtv-gui.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=VisualTV
GenericName=Medien auf den Fernseher streamen
Comment=Bilder, Videos und Musik auf den LG-Fernseher streamen
Exec=$BIN/visualtv-gui %F
Icon=visualtv
Terminal=false
Categories=AudioVideo;Video;Player;
Keywords=DLNA;TV;Fernseher;Stream;Cast;
StartupWMClass=visualtv-gui
EOF

cat >"$APPS/visualtv-play.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Auf LG wiedergeben
Comment=Auf dem LG-Fernseher abspielen
Exec=$BIN/visualtv-gui --play %F
Icon=visualtv
Terminal=false
MimeType=$MIME
Categories=AudioVideo;
StartupWMClass=visualtv-gui
EOF

if [[ "${1:-}" != "--no-autostart" ]]; then
    mkdir -p "$(dirname "$AUTOSTART")"
    cat >"$AUTOSTART" <<EOF
[Desktop Entry]
Type=Application
Name=VisualTV
Comment=Medien auf den LG-Fernseher streamen
Exec=$BIN/visualtv-gui --minimized
Icon=visualtv
Terminal=false
X-GNOME-Autostart-enabled=true
EOF
fi
refresh

# restart a running instance so the new version is used
if pgrep -x visualtv-gui >/dev/null; then pkill -x visualtv-gui; sleep 1; fi
nohup "$BIN/visualtv-gui" --minimized >/dev/null 2>&1 &
disown

echo "VisualTV installiert:"
echo "  App:         $BIN/visualtv-gui  (läuft jetzt im Tray)"
echo "  Kommandozeile: $BIN/visualtv"
echo "  Dateimanager:  Rechtsklick → Öffnen mit → „Auf LG wiedergeben“"
[[ "${1:-}" != "--no-autostart" ]] && echo "  Autostart:     $AUTOSTART"
exit 0
