# VisualTV – Plugins schreiben

Plugins erweitern VisualTV um Visualisierungen, Themes, Audio-/Videofilter (Equalizer, Geschwindigkeit, …),
Diashow-Übergänge, Fotofilter und TV-Steuerungen. Ein Plugin ist eine einzelne Datei – `.so` unter Linux,
`.dll` unter Windows – und kann beliebig viele Teile beliebiger Arten enthalten.

## Wohin damit?

| Ordner | Wofür |
|---|---|
| `~/.local/share/visualtv/plugins` (Linux), `%APPDATA%\visualtv\plugins` (Windows) | eigene Plugins, ohne Administratorrechte |
| `<Programmordner>/plugins` (Windows), `~/.local/lib/visualtv/plugins` (Linux) | mit VisualTV gelieferte Plugins |

Datei hineinlegen, VisualTV neu starten – fertig. Ein Plugin im eigenen Ordner ersetzt ein mitgeliefertes
mit derselben Kennung. Im Optionsfenster unter **Plugins** sieht man alle Plugins mit Autor, Version,
Webseite usw., schaltet Plugins und einzelne Teile an/aus und stellt sie ein. `visualtv plugins` listet sie
auf der Kommandozeile.

**Lizenz:** VisualTV steht unter der Apache License 2.0; die Schnittstelle in `sdk/` ebenso. Ein Plugin, das nur über
diese Schnittstelle andockt, gilt dort nicht als abgeleitetes Werk – eigene Plugins dürfen also unter einer
beliebigen Lizenz stehen (auch geschlossen). Die Angabe `license` erscheint im Plugins-Tab.

**Sicherheit:** Ein Plugin ist echter Programmcode mit allen Rechten des Benutzers. Nur Plugins aus
vertrauenswürdiger Quelle installieren.

## Schnittstelle und Kompatibilität

- `sdk/visualtv_plugin.h` – die Schnittstelle (reines C). Ein Plugin exportiert genau eine Funktion,
  `visualtv_plugin_init`, und gibt eine Beschreibung mit seinen Teilen zurück.
- `sdk/visualtv_sdk.hpp` – C++-Komfortschicht (nur Header, wird ins Plugin kompiliert).

Weil nur C-Strukturen und Funktionszeiger über die Grenze gehen, kann ein Plugin mit einem beliebigen
Compiler gebaut werden und hängt nicht von VisualTVs eigenen C++-Klassen ab. Die Schnittstelle wächst nur:
jede Struktur beginnt mit `struct_size`, neue Felder kommen hinten dazu. Ein Plugin nennt

- `api_version` – die Schnittstellen-Stufe, mit der es gebaut wurde (`VISUALTV_PLUGIN_API`),
- `min_api` – die älteste LG-Cast-Stufe, die es braucht (meist 1).

VisualTV lädt jedes Plugin mit `VISUALTV_PLUGIN_API_OLDEST ≤ api_version` und `min_api ≤ VISUALTV_PLUGIN_API`.
Ältere Plugins laufen also in neueren LG-Cast-Versionen weiter; ein unpassendes Plugin wird mit Begründung
im Plugins-Tab angezeigt statt geladen. Unbekannte Arten von Teilen (aus einer neueren Schnittstelle)
überspringt VisualTV still.

## Die Arten

| Art | Struktur | Was es tut |
|---|---|---|
| Visualisierung | `LgVisualization` | zeichnet jedes Bild selbst (`render`) – Werkzeuge vom Host: Punkte, Linien, Polygone, Feedback, alle Kerne |
| Theme | `LgTheme` | Farben des Programmfensters |
| Audio-/Videofilter | `LgMediaFilter` | ffmpeg-Filterkette für den Ton (`-af`) und/oder das Bild (`-vf`) |
| Diashow-Übergang | `LgSlideTransition` | Maske „altes ↔ neues Foto“ je Bildzeile |
| Fotofilter | `LgPhotoFilter` | ändert jedes Foto einer Diashow einmal |
| TV-Steuerung | `LgTvControl` | Ein-/Ausschalten über eine eigene Schnittstelle (HDMI-CEC, Hersteller-API, …) |

Jeder Teil kann **Einstellungen** haben (`LgParam`: Schieberegler, Schalter, Auswahl). VisualTV zeigt sie im
Plugins-Tab, speichert die Werte und gibt sie dem Plugin:

- in Filtertexten als Platzhalter `{id}` (z. B. `atempo={speed}`),
- sonst über `host->get_param(plugin, teil, id)` bzw. `lgsdk::param(...)`.

Mit `LG_PARAM_MAIN_WINDOW` bekommt eine Einstellung zusätzlich einen Knopf im Hauptfenster (unter den
Wiedergabe-Knöpfen), der ein kleines Feld mit den Reglern öffnet – so funktionieren Equalizer und
Abspielgeschwindigkeit. `LG_PARAM_RESTART` startet nach einer Änderung die laufende Wiedergabe an derselben
Stelle neu (nötig für Filter, die ffmpeg beim Start bekommt).

Ein Filter mit `speed` (Name der Geschwindigkeits-Einstellung) sagt VisualTV, dass er die Abspielzeit
ändert; Position und Spulen werden dann umgerechnet.

## Beispiel: Visualisierung

```cpp
#include "visualtv_sdk.hpp"
using namespace lgsdk;

class Rings {
public:
    void resize(int w, int h) { w_ = w; h_ = h; }
    void render(Canvas& c, const LgAnalysis& a, const Palette& pal, double t, double /*dt*/, const View& v) {
        c.fade(0.92f);                                   // Spuren
        if (a.beat)                                      // ein Ring je Beat
            c.circle(w_ / 2.f + v.shift(0), h_ / 2.f, h_ * (0.1f + 0.3f * a.beat_strength), 3, pal(float(t) * 0.1f));
        if (a.drop) c.fill_rect(0, 0, w_, h_, Rgb(255, 255, 255), 0.5f);  // Drop: Blitz
    }
private:
    int w_ = 0, h_ = 0;
};

static const LgVisualization kRings = visualization<Rings>("rings", "Ringe", "Ein Ring pro Beat");
static const LgExtension kExt[] = {extension(LG_EXT_VISUALIZATION, &kRings)};
LGSDK_PLUGIN(plugin_info("de.beispiel.ringe", "Ringe", kExt)
                 .version("1.0").author("Ich").email("ich@example.org").website("https://example.org")
                 .released("2026-11-07").about("Ringe im Takt").license_("MIT"))
```

Regeln für Visualisierungen: Bei 3D wird jedes Bild zweimal gezeichnet (je Auge); beim zweiten Auge ist
`dt == 0` und `v.primary()` falsch – dann nur zeichnen, nichts weiterrechnen. `v.shift(tiefe)` liefert den
Versatz für eine Tiefe von −1 (vor dem Bildschirm) bis +1 (dahinter). Alles muss schneller als Echtzeit
laufen (1080p, auch in 3D) – teure Pixel-Schleifen mit `c.parallel_rows(...)` auf alle Kerne verteilen.

## Beispiel: Filter mit Regler im Hauptfenster

```cpp
static const LgParam kParams[] = {
    slider("speed", "Geschwindigkeit", 0.5f, 2.0f, 1.0f, 0.05f, "×", 2, LG_PARAM_MAIN_WINDOW | LG_PARAM_RESTART),
};
static const LgMediaFilter kSpeed = {header(sizeof(LgMediaFilter), "speed", "Abspielgeschwindigkeit", "…"),
                                     "atempo={speed}", "setpts=PTS/{speed}", LG_FILTER_MUSIC | LG_FILTER_VIDEO, "speed"};
static const LgExtension kExt[] = {extension(LG_EXT_MEDIA_FILTER, &kSpeed, kParams, /*default_enabled*/ false)};
```

Weitere vollständige Beispiele sind die mitgelieferten Plugins im Quellcode unter `plugins/`:
Formwelle (Visualisierung), Klang (Equalizer u. a.), Tempo, Bild, Zusatz-Themes, Diashow-Extras, HDMI-CEC.

## Bauen

Linux:

```bash
g++ -std=c++17 -O3 -shared -fPIC -fvisibility=hidden -I sdk mein_plugin.cpp -o mein_plugin.so
```

Windows (MinGW, auch als Cross-Compiler unter Linux):

```bash
x86_64-w64-mingw32-g++ -std=c++17 -O3 -shared -static -I sdk mein_plugin.cpp -o mein_plugin.dll
```

Im LG-Cast-Quellcode genügt eine Zeile in `CMakeLists.txt`: `visualtv_plugin(name quelle.cpp)` – das Plugin
landet dann in `build/plugins` (dort findet es der Entwicklungs-Build) und in den Release-Paketen.
