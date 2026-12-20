# VisualTV – Handbuch

VisualTV bringt Filme, Fotos, Musik, Internetradio, den PC-Bildschirm und den PC-Ton auf den Fernseher. Dieses
Handbuch zeigt Schritt für Schritt, wie das geht. Die Installation steht in der
[Installationsanleitung](../INSTALL.md), alle technischen Einzelheiten in der [README](../README.md).

![Hauptfenster](bilder/hauptfenster.jpg)

## Inhalt

1. [Erste Schritte](#1-erste-schritte)
2. [Das Hauptfenster](#2-das-hauptfenster)
3. [Filme und Serien](#3-filme-und-serien)
4. [Musik mit Visualisierung](#4-musik-mit-visualisierung)
5. [Fotos und Diashow](#5-fotos-und-diashow)
6. [Internetradio](#6-internetradio)
7. [PC-Ton, Bildschirm und Handy-Ton](#7-pc-ton-bildschirm-und-handy-ton)
8. [Handy als Fernbedienung](#8-handy-als-fernbedienung)
9. [Fernseher verwalten](#9-fernseher-verwalten)
10. [Fire TV Stick](#10-fire-tv-stick)
11. [Plugins und Equalizer](#11-plugins-und-equalizer)
12. [Aussehen und Sprache](#12-aussehen-und-sprache)
13. [Alle Optionen im Überblick](#13-alle-optionen-im-überblick)
14. [Tastenkürzel](#14-tastenkürzel)
15. [Hilfe bei Problemen](#15-hilfe-bei-problemen)

---

## 1. Erste Schritte

1. **Fernseher einschalten.** Er muss im selben Heimnetz sein wie der PC (nicht im Gäste-WLAN).
2. **VisualTV starten.** Das Fenster öffnet sich, dazu erscheint ein Symbol im Infobereich (Tray).
3. **Fernseher auswählen.** VisualTV sucht ihn selbst; er steht oben in der Liste *Fernseher*. Fehlt er, auf das
   Radar-Symbol daneben klicken.
4. **Dateien ins Fenster ziehen** – Filme, Fotos, Musik oder ganze Ordner.
5. **▶ drücken.** Fertig.

Das Fenster zu schließen beendet VisualTV nicht: Es läuft im Tray weiter. Ganz beenden: Rechtsklick auf das
Tray-Symbol › *Beenden* (oder `Strg+Q` im Fenster).

> **Windows:** Beim ersten Start fragt die Firewall, ob VisualTV ins Netzwerk darf. Bitte *Private Netzwerke*
> zulassen, sonst kann der Fernseher nichts abholen. Fehlt FFmpeg, bietet VisualTV an, es einzurichten.

---

## 2. Das Hauptfenster

**Oben**

| Element | Bedeutung |
|---|---|
| *Fernseher* | Auswahl des Geräts, auf dem abgespielt wird |
| **＋** | weitere Fernseher dazuschalten (siehe [Mehrere Fernseher](#mehrere-fernseher-gleichzeitig)) |
| Radar-Symbol | Fernseher suchen |
| Power-Symbol | Fernseher ein-/ausschalten – erscheint nur, wenn das Gerät das über das Netzwerk kann |
| *Theme* | Aussehen der App |

**Links: der Retro-Fernseher** zeigt, was gerade auf dem echten Fernseher läuft. Das Schild in der Ecke verrät, wie:

- **DIREKT** – der Fernseher spielt die Datei, wie sie ist.
- **LIVE-ENCODING** – VisualTV wandelt die Datei beim Abspielen um, weil der Fernseher sie sonst nicht kann.
- **VISUALISIERUNG** – VisualTV erzeugt das Bild passend zur Musik.

Darunter liegt der **Filmstreifen**: klicken oder ziehen zum Springen, mit der Maus darüberfahren für eine Vorschau.
Ganz unten: Wiederholen, Zurück, Stopp, Play/Pause, Weiter und der **Lautstärkeregler** (ziehen oder Mausrad,
Doppelklick = stumm).

**Rechts: die Playlist.** Die Knöpfe darüber, von links nach rechts:

| Nr. | Knopf |
|---|---|
| 1 | Internetradio |
| 2 | PC-Ton auf den Fernseher |
| 3 | PC-Bildschirm spiegeln |
| 4 | Dateien hinzufügen |
| 5 | Ordner hinzufügen |
| 6 | Auswahl entfernen |
| 7 | Liste leeren |
| 8 | Playlist laden (`.m3u`, `.m3u8`) |
| 9 | Playlist speichern |

Einträge lassen sich mit der Maus umsortieren. Beim nächsten Start ist die Liste wieder da.

**Schnellzugriff** unten rechts: Nachtmodus, Lautstärkeausgleich und Serienmodus. Daneben geht es zu den *Optionen*
und zu den *Visualisierungen*.

**Tray-Symbol:** Linksklick öffnet oder versteckt das Fenster, Mittelklick ist Play/Pause, Rechtsklick öffnet das Menü.

**Aus dem Dateimanager (Linux):** Rechtsklick auf Datei oder Ordner › *Öffnen mit* › *Auf LG wiedergeben*. Der
Eintrag heißt so, funktioniert aber mit jedem unterstützten Fernseher.

---

## 3. Filme und Serien

![Film mit Tonspur- und Untertitelauswahl, Filmstreifen und Kapiteln](bilder/film.jpg)

- **Ton und Untertitel:** Hat der Film mehrere Tonspuren oder Untertitel, erscheinen zwei Auswahllisten unter dem
  Titel. Der Film läuft nach dem Umschalten an derselben Stelle weiter, und VisualTV merkt sich die Wahl.
- **Eigene Untertitel-Dateien:** `Film.srt` oder `Film.de.srt` neben den Film legen – sie werden automatisch
  gefunden. Größe und Position: *Optionen › Video & Untertitel*.
- **Weiterschauen:** Bei Filmen über 5 Minuten merkt sich VisualTV die Stelle und fragt beim nächsten Mal, ob es dort
  weitergehen soll. Ohne Antwort geht es nach 15 Sekunden von selbst weiter.
- **Serienmodus:** Bei Dateinamen wie `Serie.S01E02.mkv` läuft danach automatisch die nächste Folge, auch aus dem
  Ordner der nächsten Staffel.
- **Nachtmodus:** macht leise Dialoge lauter und laute Explosionen leiser.

**Kapitel** erscheinen als Rauten ◆ über dem Filmstreifen. In ihrer Nähe rastet die Maus ein, ein Klick springt genau
an den Kapitelanfang:

![Filmstreifen mit Kapitelmarken](bilder/kapitel.jpg)

---

## 4. Musik mit Visualisierung

Musik kommt nicht nur als Ton auf den Fernseher, sondern mit einer Show, die auf Beat, Melodie und Drops reagiert.
Einstellen lässt sie sich über *✦ Visualisierungen …*:

![Fenster Visualisierungen](bilder/visualisierungen.jpg)

| Einstellung | Wirkung |
|---|---|
| *Effekte* | nur angehakte Effekte kommen in die Auswahl; ein Klick zeigt die Live-Vorschau |
| *Modus* | fester Effekt, zufällig pro Titel oder Wechsel alle paar Sekunden |
| *Auflösung* | höher = schärfer, braucht aber mehr Rechenleistung |
| *Farben* | Farbschema, auch passend zum Albumcover oder zufällig wechselnd |
| *Empfindlichkeit* | wie stark das Bild auf die Musik reagiert |
| *3D* | für 3D-Fernseher mit Brille; *Oben/Unten* passt für LG Cinema 3D |
| *Drops* | was bei einem Drop passiert, z. B. Blitz, Schockwelle oder Farbexplosion |

> **Hinweis:** Das *Stroboskop* ist ab Werk aus. Blitzende Bilder können bei lichtempfindlichen Menschen epileptische
> Anfälle auslösen – auch andere Effekte und Drops enthalten schnelle Helligkeitswechsel.

**Karaoke:** Liegt neben dem Lied eine gleichnamige `.lrc`-Datei, läuft der Text mit. Fehlt sie, sucht VisualTV bei
lrclib.net danach (abschaltbar).

**Überblenden:** Aufeinanderfolgende Lieder gehen ineinander über (Standard 5 Sekunden, *Optionen › Wiedergabe*).

**Ohne Visualisierung:** den Haken *Musik als Visualisierung abspielen* oben rechts entfernen.

### Alle 40 Effekte

Die Bilder zeigen die Farben des Themes *Neon-Kino*; mit anderen Farbschemata sehen die Effekte ganz anders aus.

![Effekte 1 bis 10](bilder/effekte-1.jpg)
![Effekte 11 bis 20](bilder/effekte-2.jpg)
![Effekte 21 bis 30](bilder/effekte-3.jpg)
![Effekte 31 bis 40](bilder/effekte-4.jpg)

Was jeder Effekt macht, steht in der [README](../README.md#musik-visualisierungen).

---

## 5. Fotos und Diashow

![Diashow mit Musik](bilder/diashow.jpg)

1. Mehrere Fotos in die Playlist ziehen, dazu ein paar Lieder.
2. Das erste Foto starten.

VisualTV macht daraus ein Musikvideo: Die Fotos bewegen sich langsam und wechseln im Takt. Unter
*Optionen › Wiedergabe* lassen sich Anzeigedauer und Hintergrundmusik wählen oder die Musikvideo-Funktion abschalten.

**Datum und Ort:** Auf Wunsch blendet VisualTV ein, wann und wo ein Foto entstand. Für den Ortsnamen wird die
GPS-Position des Fotos an OpenStreetMap gesendet. Wer das nicht möchte, schaltet
*Ortsnamen über OpenStreetMap nachschlagen* aus.

---

## 6. Internetradio

![Internetradio](bilder/radio.jpg)

Den ersten Knopf über der Playlist drücken, einen Namen eingeben und *Suchen* klicken. Ein leeres Suchfeld zeigt die
beliebtesten Sender in Deutschland.

- **Doppelklick** spielt einen Sender ab.
- **★ Favorit an/aus** merkt ihn sich – Favoriten gibt es auch auf der Handy-Fernbedienung.
- **Eigene URL …** nimmt die Adresse eines beliebigen Streams.

*(Die Sender im Bild sind Beispiele.)*

---

## 7. PC-Ton, Bildschirm und Handy-Ton

| Was | So geht es | Verzögerung | Linux | Windows |
|---|---|---|---|---|
| **PC-Ton** – alles, was der PC abspielt | zweiter Knopf über der Playlist | ca. 7–10 s | ja | ja, noch wenig getestet |
| **Bildschirm per Miracast** | dritter Knopf | ca. 1–1,5 s | ja, mit passender WLAN-Karte | geplant |
| **Bildschirm per DLNA** | dritter Knopf | ca. 7 s | ja | in Arbeit |
| **Handy-Ton per Bluetooth** | *Optionen › Netzwerk › Handy koppeln …* | einige Sekunden | ja | geplant |

- Beim ersten Spiegeln fragt der Desktop, welcher Bildschirm geteilt werden soll.
- Ob Miracast oder DLNA benutzt wird und ob der Ton mitkommt, steht unter *Optionen › Video & Untertitel*.
- Wegen der Verzögerung eignet sich das Spiegeln für Präsentationen und Videos, nicht für Spiele.

---

## 8. Handy als Fernbedienung

<img src="bilder/handy.jpg" alt="Handy-Fernbedienung" width="300">

1. *Optionen › Netzwerk* öffnen.
2. Den **QR-Code** mit der Handy-Kamera scannen. Das Handy muss im selben WLAN sein.
3. Fertig. Mit „Zum Startbildschirm hinzufügen“ im Handy-Browser verhält sich die Seite wie eine App.

Ohne QR-Code: die angezeigte Adresse im Handy-Browser öffnen und die PIN eingeben. *Neue PIN* meldet alle Handys ab.

![Optionen Netzwerk](bilder/optionen-netzwerk.jpg)

---

## 9. Fernseher verwalten

![Optionen Geräte](bilder/optionen-geraete.jpg)

Unter *Optionen › Geräte* stehen alle gefundenen Fernseher. Unten sieht man, welche Formate das gewählte Gerät direkt
abspielt; alles andere wandelt VisualTV um.

**Fernseher wird nicht gefunden?** *IP-Gerät hinzufügen …* und seine IP-Adresse eintragen. Sie steht meist im
Netzwerk-Menü des Fernsehers.

**Ein- und Ausschalten:** LG-Fernseher mit NetCast (2012/13) einmal *Koppeln …*: Der Fernseher zeigt einen Code, den
man am PC eingibt. Danach schaltet der Power-Knopf ihn aus. Das Einschalten klappt nur, wenn der Fernseher im Standby
im Netzwerk bleibt.

### Mehrere Fernseher gleichzeitig

Auf **＋** neben der Auswahlliste klicken und weitere Fernseher anhaken. Alle spielen dasselbe und werden nach dem Start
aufeinander abgestimmt. Hört man trotzdem einen Versatz: *＋ › Jetzt synchronisieren*. Die Lautstärke regelt jeder
Fernseher für sich.

---

## 10. Fire TV Stick

VisualTV kann einen Fire TV Stick fernsteuern, auch mit Texteingabe über die PC-Tastatur. Einmalig muss dafür am Stick
*ADB-Debugging* eingeschaltet werden. Der Assistent führt mit Abbildungen hindurch:
Tray-Menü › *Fire TV einrichten …*

![Fire-TV-Assistent](bilder/firetv-assistent.jpg)

Unter Linux muss `adb` installiert sein (`sudo apt install adb`), im Windows-Paket ist es dabei. Danach öffnet
*📺 Fire TV …* die Fernbedienung: Pfeiltasten, Enter = OK, Esc = Zurück, H = Home, M = Menü.

---

## 11. Plugins und Equalizer

![Optionen Plugins](bilder/optionen-plugins.jpg)

Unter *Optionen › Plugins* lassen sich Erweiterungen einzeln ein- und ausschalten. Mitgeliefert sind unter anderem
Equalizer, Abspielgeschwindigkeit, Bildfilter, Fotofilter und zusätzliche Themes. Die Filter sind zunächst aus.

**Beispiel Equalizer:** bei *Klang* den Haken *Equalizer* setzen. Im Hauptfenster erscheint unter den
Wiedergabe-Knöpfen ein Knopf, der die Regler öffnet:

![Equalizer](bilder/equalizer.jpg)

**Eigene Plugins:** *Eigener Plugin-Ordner …* öffnet den Ordner, in den die Plugin-Datei gehört. Danach VisualTV neu
starten. Plugins sind Programme – nur solche aus vertrauenswürdiger Quelle verwenden.

---

## 12. Aussehen und Sprache

Das Theme lässt sich oben rechts im Hauptfenster wechseln. Neben *Neon-Kino* gibt es *Popcorn (hell)*, *Retro-VHS*,
*Mitternachtsblau* und *Terminal-Grün* sowie zwei weitere aus dem Plugin *Zusatz-Themes*:

![Vier weitere Themes](bilder/themes.jpg)

Sprache und Autostart stehen unter *Optionen › Allgemein*. Es gibt Deutsch, Englisch, Französisch, Spanisch,
Italienisch, Polnisch, Russisch und Japanisch; eine neue Sprache gilt nach dem Neustart der App.

![Optionen Allgemein](bilder/optionen-allgemein.jpg)

---

## 13. Alle Optionen im Überblick

Änderungen gelten sofort; nur Sprache und HTTP-Port brauchen einen Neustart von VisualTV.

**Wiedergabe** – Diashow, Überblenden, Lautstärkeausgleich, Serienmodus, Weiterschauen

![Optionen Wiedergabe](bilder/optionen-wiedergabe.jpg)

**Video & Untertitel** – Umwandlung, Video-Encoder, Nachtmodus, Untertitel, Bildschirm spiegeln

![Optionen Video und Untertitel](bilder/optionen-video.jpg)

**Visualisierungen** – Vorausschau bei Radio, PC-Ton und Handy; sanfter Start gegen Ton-Stottern am Anfang

![Optionen Visualisierungen](bilder/optionen-visualisierungen.jpg)

**Cache** – Zwischenspeicher ansehen und leeren. Dateien auf der Festplatte bleiben davon unberührt; mit *Leeren* bei
*Weiterschauen-Positionen* vergisst VisualTV aber die gemerkten Filmstellen.

![Optionen Cache](bilder/optionen-cache.jpg)

**Über** – Version, Lizenz, FFmpeg einrichten

![Optionen Über](bilder/optionen-ueber.jpg)

*Netzwerk*, *Geräte*, *Allgemein* und *Plugins* sind in den Kapiteln 8, 9, 12 und 11 abgebildet.

---

## 14. Tastenkürzel

| Taste | Wirkung |
|---|---|
| Leertaste | Play / Pause |
| ← / → | 10 Sekunden zurück / vor |
| Umschalt + ← / → | 60 Sekunden zurück / vor |
| Strg + ← / → | voriger / nächster Titel |
| S | Stopp |
| M | stumm |
| Entf | markierte Einträge aus der Playlist entfernen |
| Strg + Q | VisualTV beenden |

Die Medientasten der Tastatur funktionieren auch, wenn das Fenster nicht im Vordergrund ist.

---

## 15. Hilfe bei Problemen

| Problem | Lösung |
|---|---|
| **Fernseher wird nicht gefunden** | Ist er an und im selben Netz? Kein Gäste-WLAN, VPN am PC aus. Sonst *Optionen › Geräte › IP-Gerät hinzufügen …* |
| **„… holt den Stream nicht ab“** | Die Firewall blockiert. Linux: `sudo ufw allow 52380/tcp`. Windows: *Windows-Sicherheit › Firewall › App durch Firewall zulassen* und VisualTV für private Netzwerke erlauben |
| **Ton stottert am Anfang** | *Optionen › Visualisierungen › Sanfter Start* höher stellen |
| **Visualisierung ruckelt** | unter *Visualisierungen …* Auflösung oder Bilder/s verringern |
| **Film ruckelt** | Bei *LIVE-ENCODING* ist der PC zu langsam: unter *Optionen › Video & Untertitel* den Video-Encoder auf *Automatisch* lassen (nutzt NVIDIA- und Intel-Grafik, falls vorhanden). Bei WLAN-Problemen hilft ein Netzwerkkabel |
| **Bild kommt erst nach Sekunden** | normal: Der Fernseher füllt zuerst seinen Puffer |
| **Power-Knopf fehlt** | Der Fernseher lässt sich nicht über das Netzwerk schalten oder ist noch nicht erkannt |
| **Fire-TV-Vorschau ist schwarz** | normal bei Netflix & Co. (Kopierschutz) |
| **Windows startet die App nicht** | siehe [Installationsanleitung › Windows](../INSTALL.md#3--windows) |

Für die Fehlersuche sind die Protokolle `ffmpeg.log` und `http.log` nützlich. Sie liegen unter Linux in
`~/.cache/visualtv/`, unter Windows in `%LOCALAPPDATA%\visualtv\cache\`.
