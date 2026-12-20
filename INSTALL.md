# VisualTV – Installation

VisualTV streamt Bilder, Videos, Musik (mit Visualisierungen), Internetradio, den PC-Bildschirm und den PC-Ton auf
einen Fernseher im Heimnetz. Dazu kommt die Fernbedienung für einen Fire TV Stick. Es gibt VisualTV für
**Linux** und, noch in Erprobung, für **Windows**.

Wie man VisualTV bedient, zeigt das [Handbuch mit Screenshots](handbuch/README.md) (in den Programmpaketen auch als
`handbuch/Handbuch.html` für den Browser).

---

## 1 · Allgemein (gilt für beide)

**Was du brauchst**

- Einen Fernseher, der **DLNA/UPnP** kann („Medien-Renderer“). Das können fast alle Smart-TVs seit etwa 2012:
  LG NetCast/webOS, Samsung, Sony, Philips, Panasonic …
- PC und Fernseher im **selben Heimnetz** (WLAN oder Kabel). Gäste-WLAN und „AP-Isolation“ trennen die Geräte.
- Die **Firewall** des PCs muss eingehende Verbindungen auf dem Port von VisualTV erlauben (Standard **52380**,
  einstellbar unter *Optionen › Netzwerk*). Über diesen Port holt sich der Fernseher die Medien.

**Optional**

| Funktion | Voraussetzung |
|---|---|
| Fernseher ein-/ausschalten, Bildschirmfoto des TVs | LG NetCast: einmal *Optionen › Geräte › Koppeln …* |
| Handy-Fernbedienung | Handy im selben WLAN, QR-Code unter *Optionen › Netzwerk* |
| Fire TV Stick steuern | ADB-Debugging am Stick (*Fire TV einrichten …* führt durch alles) |
| Fire TV ↔ Fernseher zuordnen (CEC) | SIMPLINK / Anynet+ / Bravia Sync … am Fernseher an |
| Miracast (Bildschirm mit ca. 1 s Verzögerung) | WLAN-Karte mit Wi-Fi Direct, Fernseher mit Miracast |

**Erster Start**

1. VisualTV starten: Das Symbol erscheint im Infobereich (Tray), das Fenster öffnet sich.
2. Der Fernseher wird automatisch gesucht. Falls nicht: Fernseher einschalten, dann *Optionen › Geräte › Neu suchen*.
3. Dateien ins Fenster ziehen und auf ▶ klicken.

Einstellungen und Cache liegen bei jedem Benutzer:

| | Linux | Windows |
|---|---|---|
| Einstellungen | `~/.config/visualtv/` | `%APPDATA%\visualtv\` |
| Cache, Logs (`ffmpeg.log`, `http.log`) | `~/.cache/visualtv/` | `%LOCALAPPDATA%\visualtv\cache\` |

---

## 2 · Linux

Getestet unter Pop!_OS 24.04 (COSMIC); Ubuntu 24.04 und Debian-Abkömmlinge gehen genauso.

**Aus dem Quellcode installieren** (ohne root, nach `~/.local`):

```bash
sudo apt install cmake g++ ffmpeg qt6-base-dev curl pulseaudio-utils fontconfig libpipewire-0.3-dev   # einmalig
./install.sh                  # baut, installiert, Autostart, startet im Tray
./install.sh --no-autostart   # ohne Autostart
```

**Aus dem fertigen Paket installieren** (kein Compiler nötig):

```bash
sudo apt install ffmpeg libqt6widgets6 libqt6network6 libqt6dbus6 libpipewire-0.3-0 curl pulseaudio-utils fontconfig
unzip VisualTV-*-linux-x64.zip && cd VisualTV-*-linux-x64
./install.sh
```

**Aktualisieren:** die neue Version genauso installieren. `install.sh` ersetzt die Programme und startet VisualTV neu;
eine laufende Wiedergabe wird dabei beendet. Einstellungen bleiben erhalten.

**Deinstallieren:** `./install.sh --uninstall`. Einstellungen (`~/.config/visualtv`), Cache (`~/.cache/visualtv`) und
eigene Plugins (`~/.local/share/visualtv/plugins`) bleiben liegen und können von Hand gelöscht werden.

**Optional**

```bash
sudo apt install adb                 # Fire TV Stick steuern
sudo apt install libqrencode4        # QR-Code für die Handy-Fernbedienung
```

- **Bildschirm spiegeln** fragt beim ersten Mal über das Desktop-Portal nach Erlaubnis. „Merken“ anhaken,
  dann fragt es nicht wieder.
- **Handy-Ton per Bluetooth**: *Optionen › Netzwerk › Handy koppeln* macht den PC 3 Minuten lang sichtbar.
- **Miracast-Name**: Damit der Fernseher den PC nicht als „[No Name]“ anzeigt, einmal als root installieren:

  ```bash
  sudo install -m 0755 extras/visualtv-p2p-name /usr/local/sbin/
  sudo install -m 0644 extras/visualtv-p2p-name.service /etc/systemd/system/
  sudo systemctl enable --now visualtv-p2p-name.service
  ```

- **Firewall** (falls `ufw` aktiv): `sudo ufw allow 52380/tcp` und für die Gerätesuche `sudo ufw allow 1900/udp`.

---

## 3 · Windows

> **Status: in Erprobung.** Die Windows-Version wird auf Linux gebaut (Cross-Build) und ist auf echtem Windows
> noch nicht durchgetestet. Rückmeldungen sind willkommen.

**Voraussetzung:** Windows 10 (Version 1903 oder neuer) oder Windows 11, 64 Bit.

**Installieren**

1. **Vor dem Entpacken:** Rechtsklick auf die ZIP-Datei → *Eigenschaften* → unten **„Zulassen“** anhaken → OK.
   (Sonst markiert Windows jede entpackte Datei als „aus dem Internet“. Das passiert auch bei Kopien von einer
   Netzwerkfreigabe, die über ihre IP-Adresse angesprochen wird.)
2. Entpacken, egal wohin (z. B. in den Download-Ordner). Qt und adb sind dabei, es muss nichts weiter installiert
   werden – auch kein Git, kein Python o. Ä.
3. **Einmalig** (nur bei signierten Paketen, Ordner `zertifikat`): `zertifikat\zertifikat-installieren.cmd`
   doppelklicken und die Administrator-Abfrage bestätigen. Damit vertraut der PC den Programmen von „Patrick Baumgartner (BlackPro)“. Das Zertifikat ist selbst
   ausgestellt und gilt nur auf PCs, auf denen es so eingetragen wurde.
4. **`installieren.cmd` doppelklicken.** Das kopiert VisualTV ohne Administratorrechte nach
   `%LOCALAPPDATA%\Programs\VisualTV`, legt Verknüpfungen im Startmenü und auf dem Desktop an und startet die App.
   (Wer nichts installieren will, startet einfach `visualtv-gui.exe` im entpackten Ordner.)
5. **FFmpeg einrichten:** FFmpeg ist ein eigenständiges Projekt mit eigener Lizenz und daher nicht im Paket. Fehlt es,
   bietet VisualTV beim Start an, es einzurichten: Lizenzbedingungen (GPL v3) lesen und zustimmen, dann lädt die App
   den aktuellen Windows-Build von [BtbN/FFmpeg-Builds](https://github.com/BtbN/FFmpeg-Builds) (ca. 100–200 MB),
   entpackt ihn nach `%LOCALAPPDATA%\visualtv\ffmpeg\bin` und trägt den Ordner in den Benutzer-`PATH` ein. Später
   jederzeit unter *Optionen › Über › FFmpeg › Einrichten …*
6. Beim ersten Start fragt die **Windows-Firewall**, ob VisualTV im Netzwerk kommunizieren darf.
   **„Private Netzwerke“ zulassen**. Ohne diese Erlaubnis findet der Fernseher die Medien nicht.
   Das Heimnetz muss in Windows als **privates Netzwerk** eingestellt sein
   (*Einstellungen › Netzwerk und Internet › Eigenschaften*).
7. Optional: Für den **Autostart** eine Verknüpfung zu `visualtv-gui.exe --minimized` in den Autostart-Ordner legen
   (`Win+R` → `shell:startup`).

**Deinstallieren:** Startmenü › *VisualTV deinstallieren* (oder `deinstallieren.cmd`). Einstellungen in
`%APPDATA%\visualtv` und FFmpeg in `%LOCALAPPDATA%\visualtv\ffmpeg` bleiben erhalten; wer alles loswerden will, löscht
diese Ordner von Hand. Wurde nichts installiert, genügt es, den entpackten Ordner zu löschen.

**Aktualisieren:** neues ZIP entpacken und wieder `installieren.cmd` ausführen. Der alte Programmordner wird komplett
ersetzt, Einstellungen bleiben erhalten. Eigene Plugins gehören deshalb nach `%APPDATA%\visualtv\plugins`, nicht in den
Programmordner.

**Wenn Windows den Start trotzdem verweigert** (blaues Fenster ohne „Trotzdem ausführen“): Das ist die
**Intelligente App-Steuerung** von Windows 11. Sie lässt nur Programme mit einem Zertifikat einer offiziellen
Zertifizierungsstelle zu; selbst ausgestellte Zertifikate erkennt sie nicht an. Prüfen unter
*Windows-Sicherheit › App- & Browsersteuerung › Intelligente App-Steuerung*. Ausschalten hilft, lässt sich aber
ohne Neuinstallation von Windows nicht wieder einschalten. Die Alternative ist ein offizielles Zertifikat.

**Unterschiede zu Linux**

| Funktion | Windows |
|---|---|
| Medien, Visualisierungen, Radio, Fernbedienung, Fire TV | ✅ wie unter Linux |
| Medientasten der Tastatur | ✅ während VisualTV etwas abspielt |
| Bildschirm spiegeln (DLNA) | 🚧 in Arbeit (Windows Desktop Duplication) |
| PC-Ton | ✅ eingebaut (WASAPI-Loopback, nichts zu installieren), optional PC stumm – auf echtem Windows noch ungetestet |
| Miracast | 🚧 geplant: über den in Windows eingebauten Sender (`Win+K`) |
| Handy-Ton per Bluetooth | 🚧 geplant (Windows als Bluetooth-Lautsprecher) |

### Windows-Paket bauen (für Entwickler, auf Linux)

```bash
sudo apt install g++-mingw-w64-x86-64-posix cmake qt6-base-dev python3-venv python3-markdown
TC=~/.local/share/lgcast-wintc; mkdir -p $TC && cd $TC
python3 -m venv venv && ./venv/bin/pip install aqtinstall
./venv/bin/aqt install-qt windows desktop 6.4.2 win64_mingw --outputdir qt   # gleiche Version wie das Linux-Qt
# Android platform-tools nach $TC/dl-adb/platform-tools (FFmpeg wird nicht mitgeliefert, die App richtet es ein)
cd -; win/package.sh          # → dist/VisualTV-<version>-windows-x64.zip
```

**Signieren:** Liegen `blackpro-codesign.key` und `.crt` in `~/.config/lgcast-signing/` (eigenes Verzeichnis:
`VISUALTV_SIGN_DIR`) und ist `osslsigncode` installiert, signiert `win/package.sh` alle noch unsignierten `.exe`/`.dll`
mit Zeitstempel und legt das Zertifikat samt Installer in `zertifikat/`. Der private Schlüssel gehört nie ins Projekt.

Die CMake-Toolchain liegt in `cmake/mingw-w64-x86_64.cmake`. Die Windows-spezifischen Teile stecken in
`src/process_win.cpp`, `src/sockets.hpp`, `gui/mpris_win.cpp`, `gui/phoneaudio_win.cpp` und `win/`
(Manifest mit UTF-8-Codepage, Icon, Versionsinfo).

---

## 4 · Release-Pakete bauen

```bash
./release.sh                  # alle drei Pakete nach dist/
./release.sh linux windows    # nur die genannten (source | linux | windows)
```

| Paket | Inhalt | Verwendung |
|---|---|---|
| `VisualTV-<v>-source.zip` | Quellcode ohne Build-Ordner und Testmedien | entpacken, `./install.sh` (baut selbst) |
| `VisualTV-<v>-linux-x64.zip` | fertige Programme in `bin/`, mitgelieferte Plugins in `lib/visualtv/plugins/`, Plugin-SDK in `sdk/`, `install.sh`, Icon, Anleitungen | entpacken, `./install.sh` (kein Compiler nötig; braucht `ffmpeg` und die Qt-6-Laufzeit, z. B. Ubuntu/Pop!_OS 24.04) |
| `VisualTV-<v>-windows-x64.zip` | alle Programme + Qt, adb, mitgelieferte Plugins in `plugins\`, Plugin-SDK in `sdk\`, `installieren.cmd` / `deinstallieren.cmd` | entpacken, `installieren.cmd` doppelklicken; FFmpeg richtet die App beim ersten Start ein |

Welche Programme in die Pakete kommen, bestimmen die `install(TARGETS …)`-Zeilen in `CMakeLists.txt`.
Neue Programme landen dadurch automatisch in den Paketen.
Mitgelieferte Plugins werden mit `visualtv_plugin(name quelle.cpp)` in `CMakeLists.txt` eingetragen und landen
ebenso automatisch in beiden Programmpaketen (Linux: `lib/visualtv/plugins`, Windows: `plugins\`, dort auch
signiert). Eigene Plugins schreiben: `sdk/PLUGINS.md` in den Programmpaketen.
