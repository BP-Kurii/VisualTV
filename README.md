# VisualTV

Filme, Fotos, Musik, Internetradio, PC-Bildschirm und PC-Ton vom PC auf den Fernseher streamen – an jeden
DLNA/UPnP-Fernseher im Heimnetz (entwickelt und getestet mit einem LG 55LA9659, NetCast 4.0). Musik läuft dabei als
beat-reaktive Visualisierung mit 40 Effekten. VisualTV ist eine Qt6-Tray-App für **Linux** und, noch in Erprobung,
für **Windows**.

![Hauptfenster von VisualTV](handbuch/bilder/hauptfenster.jpg)

- **📖 [Handbuch mit Screenshots](handbuch/README.md)** – Bedienung Schritt für Schritt
- **💾 [Installationsanleitung](INSTALL.md)** – Linux und Windows ausführlich, Pakete selbst bauen

**Das kann VisualTV**

- Filme und Serien mit Tonspur-/Untertitelwahl, Kapiteln, Weiterschauen, Serien- und Nachtmodus
- Musik mit 40 Visualisierungen, Überblenden, Karaoke und 3D für 3D-Fernseher
- Fotos als Diashow im Takt der Musik
- Internetradio, PC-Ton, Bildschirm spiegeln (Miracast/DLNA) und Handy-Ton per Bluetooth
- mehrere Fernseher gleichzeitig und synchron
- Handy als Fernbedienung, Fernbedienung für den Fire TV Stick
- was der Fernseher nicht abspielen kann, wird live umgewandelt
- Oberfläche in 8 Sprachen, erweiterbar mit Plugins

## Installation

### Linux

Getestet unter Pop!_OS 24.04; Ubuntu 24.04 und verwandte Distributionen gehen genauso. Installiert wird ohne root
nach `~/.local`.

**Aus dem Quellcode:**

```bash
sudo apt install cmake g++ ffmpeg qt6-base-dev curl pulseaudio-utils fontconfig libpipewire-0.3-dev   # einmalig
./install.sh                  # baut, installiert, richtet Autostart ein, startet im Tray
./install.sh --no-autostart   # ohne Autostart
```

**Aus dem fertigen Paket** `VisualTV-<version>-linux-x64.zip` von der
[Download-Seite](https://github.com/BP-Kurii/VisualTV/releases) (kein Compiler nötig):

```bash
sudo apt install ffmpeg libqt6widgets6 libqt6network6 libqt6dbus6 libpipewire-0.3-0 curl pulseaudio-utils fontconfig
unzip VisualTV-*-linux-x64.zip && cd VisualTV-*-linux-x64
./install.sh
```

Optional: `adb` (Fire TV Stick), `libqrencode4` (QR-Code für das Handy). Firewall: `sudo ufw allow 52380/tcp`.
Entfernen: `./install.sh --uninstall`.

### Windows

> **In Erprobung:** Die Windows-Version wird unter Linux gebaut und ist auf echtem Windows noch nicht durchgetestet.
> Bildschirm spiegeln und Handy-Ton fehlen dort noch.

Voraussetzung: Windows 10 (ab 1903) oder Windows 11, 64 Bit. Das Paket gibt es auf der
[Download-Seite](https://github.com/BP-Kurii/VisualTV/releases).

1. Rechtsklick auf `VisualTV-<version>-windows-x64.zip` › *Eigenschaften* › **Zulassen** anhaken, dann entpacken.
2. Falls der Ordner `zertifikat` enthalten ist: `zertifikat\zertifikat-installieren.cmd` doppelklicken und bestätigen.
3. **`installieren.cmd`** doppelklicken (keine Administratorrechte nötig).
   Das öffentliche Paket ist nicht signiert: Meldet sich SmartScreen („Der Computer wurde durch Windows geschützt“),
   auf *Weitere Informationen* › *Trotzdem ausführen* klicken.
4. Beim ersten Start **FFmpeg einrichten** lassen und in der Windows-Firewall **Private Netzwerke** zulassen.

Entfernen: Startmenü › *VisualTV deinstallieren*. Meldet Windows einen blockierten Start, hilft die
[ausführliche Anleitung](INSTALL.md#3--windows).

## Bedienung

- **Tray-Icon**: Linksklick öffnet/versteckt das Fenster, Mittelklick = Play/Pause, Rechtsklick = Menü.
  Fenster schließen → App läuft im Tray weiter („Beenden“ im Tray-Menü beendet sie).
- **Dateimanager**: Rechtsklick auf Bild/Video/Musik/Ordner → *Öffnen mit* → **Auf LG wiedergeben**.
- **Playlist**: Dateien/Ordner ins Fenster ziehen, per Drag & Drop umsortieren, als `.m3u8`
  speichern/laden. Die letzte Liste wird beim Start wiederhergestellt.
- **Laufende App steuern**: `visualtv-gui --next | --prev | --toggle | --stop` (z. B. für eigene Tastenkürzel).
- **Medientasten** (Play/Pause, Stop, Weiter, Zurück) über MPRIS – funktioniert mit jeder Tastatur,
  zusätzlich Steuerung im COSMIC-Sound-Applet und per `playerctl`.
- **Tastenkürzel im Fenster**: Leertaste Play/Pause · ←/→ ±10 s · Umschalt+←/→ ±60 s ·
  Strg+←/→ Zurück/Weiter · S Stopp · M Stumm · Entf entfernt Einträge.
- **Zeitleiste**: Filmstreifen mit Vorschaubildern – klicken/ziehen zum Springen, Hover zeigt Vorschau.
- **Lautstärke-Regler**: ziehen oder scrollen, Doppelklick = stumm.

## Musik-Visualisierungen

Musik wird auf dem Fernseher als beat-reaktive Visualisierung abgespielt: `visualtv-viz` analysiert
das Audio (FFT, 64 Bänder, Beat-Erkennung), rendert die Effekte in Echtzeit auf allen CPU-Kernen und
kodiert Bild + Original-Ton live als H.264/AAC – Bild und Ton sind dadurch immer synchron.

| Effekt | |
|---|---|
| Tunnel | Flug durch einen Neon-Tunnel, Bass gibt Gas; leuchtende Tore kommen vorab heran und rauschen genau auf dem Beat an der Kamera vorbei (gehaltener Bass = Lichttunnel aus vielen Toren), Tempo nach BPM |
| Feuerwerk | Raketen steigen vorab auf und explodieren genau auf dem Beat (2 s Vorausschau; beim PC-Ton/Radio aus dem Tempo vorhergesagt). Die Bombe folgt dem Klang: tiefe Beats = große (oft goldene) Chrysanthemen, helle Beats = mehrere kleine Knister-Bomben, gehaltener Bass = lang glühende Trauerweide. Skyline mit wechselnden Fensterlichtern |
| Neon-Ring | kreisförmiges Spektrum mit Warp-Sog |
| Plasma | Demoszene-Plasma mit Stereo-Oszilloskop |
| Hyperraum | Sternenflug, Warp im Takt; Lichtkugeln wachsen aus dem Sternenfeld und fliegen genau auf dem Beat vorbei, beim Drop Hyperraumsprung mit Lichtblitz |
| Traumwelle | Milkdrop-artiges Feedback mit Lissajous-Figuren |
| Formwelle | *(mitgeliefertes Plugin)* wie Traumwelle, aber mit Formen: Herz, zerbrochenes Herz, Pik, Kreuz, Karo, Flasche, Cocktailglas, Plus, Dollar, Stern, Note, Notenpaar, Blitz, Mond, Unendlich, Krone, Haus, Blume, Pfeil, Ausrufezeichen, ω, Ω, Mann, Frau, Frau + Mann (wie auf Ampeln und Toilettenschildern) – vorne eine Form als Welle, deren Wände mit der Melodie zittern, im Hintergrund eine zweite Form als große Echo-Umrisse; nach 16 Beats (frühestens nach 6 s) fließt jede weich in die nächste, die beiden zeitversetzt, beim Drop früher; kräftige Bassschläge lassen zufällig den oberen, unteren, linken oder rechten Bildrand über die ganze Länge aufleuchten, beim Drop alle vier |
| Bühne 3D | rotierender 3D-Equalizer mit Spiegelboden; sechs Moving Heads mit echten Lichtkegeln im Nebel und Lichtflecken am Boden, die ihre neue Position genau auf dem Beat erreichen (beim Drop ins Publikum) |
| Röhre | Flug durch eine kurvige Röhre; Lichtringe rasen heran und passieren die Kamera genau auf dem Beat (gehaltener Bass = Lichtband), Tempo nach BPM |
| Gewitter | Blitze genau auf dem Beat: vorher leuchtet die Wolke von innen auf und ein schwacher Vorblitz kriecht herab; tiefe Beats schlagen am Boden ein, helle zucken von Wolke zu Wolke, ein gehaltener Bass lässt den Blitz mehrfach nachflackern, beim Drop mehrere Einschläge; Regen nach Lautstärke |
| Spektrum-Balken | klassischer Equalizer mit Spiegelung, fallenden Peaks und Funken |
| Partikel-Galaxie | rotierende Spiralgalaxie, Schockwellen im Takt |
| Feuer & Rauch | Flammen nach dem Spektrum, aufsteigender Rauch, Funkenflug im Beat |
| Schwarzes Loch | Gravitationslinse, Akkretionsscheibe mit Photonenring; Materieklumpen spiralen hinein und schlagen genau auf dem Beat am inneren Rand ein (Aufflackern + Ringblitz), gehaltener Bass = langer Materiestrom mit Jets, Jets beim Drop |
| Synthwave | Neon-Gitter rollt heran, gestreifte Sonne, Berge tanzen im Spektrum, Palmen; Wellen im Gitter und Neon-Torbögen über der Straße kommen vorab heran und passieren die Kamera genau auf dem Beat (gehaltener Bass = mehrere Bögen), die Sonne glüht auf, Tempo nach BPM |
| Nebelflug | Flug durch farbige kosmische Gaswolken, die im Bass aufleuchten |
| Planet mit Ringen | Gasriese, Partikelringe reagieren auf die Frequenzbänder, Monde |
| Polarlicht | Lichtvorhänge über Bergen, Spiegelung im See |
| Lasershow | Laserfächer im Nebel (Nebelstruktur im Strahl sichtbar), jede Bewegung endet genau auf dem Beat; Hi-Hats zerhacken die Strahlen, lange Bässe und Drops legen eine Laserdecke; Muster wechseln alle 16 Beats und bei Drops |
| Ozean | mondbeschienenes Meer mit echten Wellen (Kämme verdecken, was dahinter liegt) und feinem Kräuseln; die Dünung wächst mit dem Bass, Brecher rollen vom Horizont heran und brechen genau auf dem Beat vor der Kamera – mit Schaumkrone und Gischt, die aus dem Bild spritzt |
| Kaleidoskop | spiegelt wechselnde Effekte zu einem rotierenden Mandala |
| Sonnensystem | Planeten mit Monden und Ringen, Sonnenflammen im Beat, Kometen, Milchstraße mit Gewitter, wandernde Kamera |
| Beat-Ansturm | Kugeln, Quallen und Kurvenbälle fliegen von oben und von den Seiten heran und zerplatzen auf dem Beat kurz vor der Kamera; je schneller die Musik, desto mehr und schneller. Lange Bässe werden zu langen „Bass-Schlangen“, Höhen lassen Boden und Lichtsäulen funkeln, die Kamera schaut ±45° umher |
| Weltraum-Shooter | Arcade-Seitenscroller: Asteroiden, Gegner und deren Schüsse kommen vorab angeflogen, das Schiff weicht genau auf dem Beat aus und schießt Gegner auf dem Beat ab; Punktezähler, Milchstraße, Planeten, Parallax-Sterne, Hyperraum und Superstrahl beim Drop |
| Disco | dunkler Club im Nebel: Diskokugel mit Lichtpunkten, Moving Heads mit sichtbaren Lichtkegeln, LED-Tanzfläche, Lichterorgel, Lauflichter, Laser, Stroboskop beim Drop; Kamera schwenkt ±20° |
| Code-Regen | fallende Zeichen in vier Tiefenebenen (echtes 3D am 3D-TV), Köpfe blitzen im Beat, Ringe laufen durch den Code, Spektrum von unten, drehende 3D-Figuren aus Zeichen; beim Drop erst Stillstand, dann Neustart |
| Korallenriff | unter Wasser: kräftige Lichtstrahlen von der Oberfläche, die Riff, Sand und Fische dort beleuchten, wo sie auftreffen; ein buntes Riff aus vielen einzelnen Korallen (orange, pink, gelb, violett, rot, türkis), im Schatten blaustichig; die Korallen wachsen mit dem Spektrum und leuchten an den Spitzen; ein Fischschwarm stiebt im Beat auseinander, Quallen stoßen sich im Takt nach oben, Luftblasen mit den Höhen, beim Drop ein Blasenschwall |
| Glühwürmchen | Sommernacht über einer Wiese mit Baumreihe, Mond und Nebel: hunderte Glühwürmchen blinken – bei jedem Beat die, die zu seinem Klang passen; Gras wiegt sich mit den Mitten, beim Drop leuchten alle auf und steigen |
| Vulkan | Nachts am Vulkan: eine Lavafontäne spielt mit dem Bass, Beats werfen Lavabrocken hoch; Lavaflüsse mit dunkler Kruste und glühenden Rissen kriechen die Flanken hinab, die Aschesäule wird von unten rot angeleuchtet; im Aufbau glüht der Krater und der Boden bebt, beim Drop Ausbruch mit Druckwelle durch die Wolken und Vulkanblitzen |
| Wüstennacht | Tiefflug über mondbeschienene Dünen mit scharfen Kämmen – die Kamera weicht den Dünen aus und kurvt durch die Täler; die Sterne leuchten mit dem Spektrum (links Bass … rechts Höhen), helle Beats schicken Sternschnuppen, die Mitten wehen Sand über den Boden, das Tempo folgt dem Bass; beim Drop ein Meteorschauer mit Feuerkugel |
| Flüssigmetall | Chrom-Ferrofluid in 3D: 32 spitze Stacheln rundum wachsen mit ihrem Frequenzband und wandern beim Drehen um den Tropfen (nach vorn/hinten gedrehte ziehen sich ein); Satelliten-Tropfen kreisen auf schrägen Bahnen vor und hinter dem Körper (in 3D mit echter Tiefe, die hinteren verdeckt); jeder Beat schickt eine Welle über das Chrom, die Studiolichter in der Spiegelung drehen sich, im Aufbau zittert er; beim Drop spritzen Tropfen auf den Zuschauer zu |
| Fraktalflug | endloser Zoom ins Apfelmännchen zu immer neuen Stellen, Tempo nach dem Bass, Farben rollen im Takt, beim Drop ein Geschwindigkeitsschub; passt die Auflösung automatisch an die CPU an |
| Würfelwand | Wand aus 220 Würfeln: jede Spalte drückt mit ihrem Frequenzband heraus (Bass in der Mitte), Beats schicken Wellen durch die Wand, beim Drop fliegt sie auseinander und baut sich wieder auf; die Kamera fliegt alle 8 Beats in eine neue Einstellung (steil von der Seite, von oben/unten, nah an einen Teil der Wand), im Aufbau fährt sie heran |
| DJ-Pult | aus Sicht des DJs: zwei Player mit drehenden Jogwheels, auf dem Display des laufenden Players zieht die echte Wellenform vorbei, Mischpult mit Pegeln und Fadern; alle 32 Beats blendet der DJ aufs andere Deck über; dahinter springt die Menge im Takt in die Höhe, Lichtkegel von der Traverse und vom Boden schwenken durch den Nebel, eine Lichterorgel spielt Bässe/Mitten/Höhen, Lauflichter jagen über Traverse und Pultkante, die Discokugel wirft Lichtpunkte durch den Raum; im Aufbau gehen die Hände langsam hoch, beim Drop Strobo |
| Feuertiere | Tiere aus Neonlinien (Kontur und Innenzeichnung), die brennen wie Ghost Rider: Flammen züngeln aus den Linien nach oben, stärker mit dem Bass, beim Drop geht das ganze Tier in Flammen auf und die Augen glühen; aufsteigende Glut, Hitzeflimmern. Alle 16 Takte ein anderes Tier: ein **Leopard** (aus einem Skelett gezeichnet, mit Rosetten, Schnurrhaaren und langem Schwanz) sprintet im Galopp – ein Sprung pro Beat – oder schleicht bei ruhiger Musik tief geduckt durch die nächtliche Savanne mit Mond, Akazien und vorbeiziehendem Gras; ein **Turmfalke** steht im Rüttelflug am Nachthimmel zwischen ziehenden Wolken (Federn und Schwanzbänderung gezeichnet), Flügelschlag im Takt |
| Eine Linie | eine einzige Neonlinie auf dunklem Grund ist der Boden (sanfte Hügel bis zum Bildrand) und wächst zu Figuren, die im Takt leben: Spaziergänger, Tänzer, Reiter auf galoppierendem Pferd, Katze mit schwingendem Schwanz, Vogel an der Schnur, Haus mit Rauch, Auto mit rollenden Rädern, schlagendes Herz, wiegender Baum, springender Delfin, Hund (wedelt, bellt auf dem Beat), zwei Augen (blicken umher, blinzeln), hüpfende Musiknoten, Bassboxen (Membranen pumpen), ein rundlicher Kerl mit winkenden Händen, ein Turmfalke im Rüttelflug, von vorn (weit ausgebreitete Flügel mit gefingerten Spitzen, Kopf mit Augen und Hakenschnabel, hängende Beine mit Krallen, gefächerter Schwanz; die Linie läuft in die linke Flügelspitze und aus der rechten wieder hinaus, der Schwanz hängt unter die Linie; er schlägt im Takt mit den Flügeln, bei lauter Musik doppelt so schnell, neigt sich alle zwei Takte etwas und dreht den Kopf) – alles ein durchgehender Strich; die Linie ist dünn und hell, um sie ein weicher Lichtschein (Bloom), der auf dem Beat aufblüht; lange Leuchtspuren ziehen wirbelnd nach außen (wie bei Traumwelle), dahinter ein Flug durch Lichtpunkte und Neonringe, die aus der Tiefe herankommen – in 3D von weit hinter bis vor den Bildschirm; beim Auto ziehen Bäume, Häuser und Laternen vorbei, beim Reiter (abwechselnd Trab und Galopp) Bäume, Felsen und Büsche; in der Begegnung trägt sie Pferdeschwanz oder Schleife; alle 8 Takte verwandelt sich die Linie in die nächste Figur; dazwischen kleine Szenen über mehrere Takte – eine Wanderung über Berg und Tal (die Landschaft zieht unter der Figur durch), zwei begegnen sich, prallen zusammen, die Kamera wirbelt immer schneller, dann kommen sie sich näher und ein Herz steigt aus der Linie, jemand läuft frontal auf die Kamera zu, bis er das Bild füllt; die Kamera kreist um die Ebene der Linie (still, langsam, schnell oder pendelnd, Tempo nach den Beats der letzten 3 s), die Linie pulsiert auf dem Beat, beim Drop springt sie zu einem Ring, der mit dem Spektrum pulsiert; Leuchtspuren driften nach außen, im Hintergrund blitzen Lichter auf dem Beat |
| Tanzfläche | Silhouetten-Tänzer mit farbigem Randlicht auf einer Leuchtfliesen-Tanzfläche, Scheinwerfer werfen Lichtkegel durch den Nebel und Lichtflecken auf den Boden; der Tanzstil kommt aus dem Genre-Tag (bei Jumpstyle auch aus dem Titel) oder wird aus dem Klang geschätzt (Tempo, Hi-Hats auf den Achteln, Offbeat-Percussion, Sub-Bass, Unruhe der oberen Mitten, rauschartig-gleichmäßige Gitarrenwand): **Clubtanz** (Menge mit Bounce, Step-Touch, Fist-Pump, Disco-Pointing, Running Man, Hüftkreisen; beim Drop springen alle), **Pop** (Solotänzerin, bei mehr Energie mit zwei Backgroundtänzerinnen: Hüftschwung mit Arm über dem Kopf, „Pyramide“ mit Körperwelle, Drehung und Po-Wackeln mit dem Rücken zur Kamera, Hände am Körper entlang, Bauchtanz-Shimmy) – Pop und Club wechseln sich ab, **Breakdance** (1–5 B-Boys, synchron oder im Kanon: Toprock, Roboter, Arm-Move hinter dem Rücken, Six-Step, Windmühle, Schildkröte, Freeze, Headspin; harte Kameraschnitte alle 8 Beats, beim Drop *Bullet-Time* – der Solist friert in der Luft ein, die Kamera kreist um ihn), **Lambada** (eng umschlungen, Beine ineinander, seine Hände an ihrer Hüfte, sie wackelt mit dem Po; Drehung unter seiner Hand, Dip) und **Tango** (Promenade, Kopfdrehungen, Gancho, Dip) – Latin-Lieder wechseln zufällig zwischen beiden, **Headbangen** (Nicken, Kreisen aus der halben Hocke, seitliches Peitschen, Luftgitarre, fliegende Haare), **Schmusetanz** für langsame Lieder, **Jumpstyle** (links-links-links, rechts-rechts, Kick, dazu halbe und ganze Drehungen, Vierteldrehungen bei jedem Sprung, Kick mit Drehung), **Rockband** für Rock (Schlagzeuger am Drumset, Gitarrist und Bassist, Sänger am Mikroständer; Balladen ruhig, laute Stellen mit Kopfnicken, beim Drop Rock-Posen; wechselt mit Headbangen, bei Balladen gelegentlich statt Schmusetanz), **Rap** (ein oder zwei Rapper, Mikro am Mund, gehen auf jedem Beat in die Knie, der freie Arm hackt weit hoch und runter, zeigt ins Publikum, winkt; wechselt mit Breakdance), **Ballett** für Klassik (Ballerinen im Tutu: Port de bras mit Plié und Relevé, Arabesque, Pirouetten, Pas de bourrée, beim Drop Grand jeté), **Kawaii-Metal** (drei Idols mit Zöpfen: Herz über dem Kopf, Katzenpfoten, Idol-Sprünge – dann Headbangen mit fliegenden Zöpfen), **90er-Dance** (Sängerin, Rapper und zwei Backgroundtänzerinnen synchron: Arm-Rolls, Faust nach oben, Aerobic-Kicks, Hände hoch, Klatschen über dem Kopf), **Bhangra** (Gruppe im V: Glühbirnen-Drehung der Hände über dem Kopf, Schulter-Hüpfen, Sprünge auf einem Bein, halbe Hocke), **Hakken** für Gabber/Happy Hardcore (zwei Schritte pro Beat: Running Man, Fersenkicks, Seitkicks, Oberkörper fast ruhig, Fäuste pumpen), **Rock'n'Roll** (Jive-Paare: Triple-Steps, Rock-Step, Flick-Kick, sie dreht sich unter seinem Arm, beim Drop Hebefigur; wechselt mit der Rockband), **Schunkeln** für Schlager und Volksmusik (Reihe Arm in Arm, die hin und her schunkelt – oder eine Polonaise, die in einer Acht über die Fläche zieht), **70er-Disco** (Solotänzer mit Zeigefinger nach oben und quer zur Hüfte, Hustle, Bump mit Klatschen, Bus Stop mit Drehung, mit mehr Energie eine Tänzerreihe dahinter), **60er-Twist** für Twist, Beat, Surf und Motown (Partymenge: Twist bis ganz nach unten in die Knie und wieder hoch, Twist auf einem Bein, Go-Go-Figuren Swim, Monkey, Pony, Hitchhike, Watusi; wechselt mit Rock'n'Roll); die Epoche erkennt VisualTV auch am Erscheinungsjahr (Liedinfos online: Rock vor 1960 = Rock'n'Roll, Rock/Pop 1960–1966 = Twist, Dance/Pop 1974–1981 = Disco, Euro-Disco ab 1983 = Pop; Latin-Rock wie Santana spielt die Rockband); alle Bewegungen landen auf dem Beat |
| Neon-Stadt | nasse Straße bei Nacht, langsame Fahrt zwischen Hochhäusern: jedes Leuchtschild (mit Schriftzeichen) hängt an einem eigenen Frequenzband – die Straße als Equalizer; Hi-Hats lassen sie flackern, der Beat lässt alle aufleuchten, Läden, Autos, Regen, alles glüht im Dunst und spiegelt sich verwischt im Asphalt; im Aufbau flackert der Strom, beim Drop ein Blitz |
| Pulsar | rotierender Neutronenstern: seine zwei Lichtstrahlen zeigen genau auf jedem Beat zum Zuschauer (Lichtblitz) und beleuchten das Gas des Supernova-Rests; Magnetfeldlinien drehen mit, beim Drop eine Sternbeben-Schockwelle |
| Rhythmus-Lauf | eine Leuchtfigur läuft vor einer Skyline, deren Häuser mit dem Spektrum wachsen; Hindernisse kommen genau auf den Beats an – tiefe Beats = Block (Sprung), helle = Laserschranke (Rutschen), gehaltener Bass = Lücke (Weitsprung) –, Lichtkugeln zwischen den Beats werden eingesammelt, beim Drop Leuchtspur |

Einstellungen: *Einstellungen → Musik-Visualisierungen …* (auch im Tray-Menü): an/aus, Effekte
einzeln aktivieren, Modus (fest / zufällig pro Titel / Wechsel alle N s mit Überblendung),
Auflösung 540p bis 4K (über 1080p: max. 30 fps, intern halbe Auflösung + Hochskalierung,
nur für TVs mit 4K-H.264 – lehnt der Fernseher ab, schaltet VisualTV automatisch auf 1080p und merkt
sich das pro Gerät), 25–60 fps, 31 Farbschemata oder „Zufällig“ (alle 10–30 s ein
neues Schema mit weicher Überblendung), Empfindlichkeit, Bildqualität, Titel-Einblendung –
mit Live-Vorschau. Der Retro-TV im Hauptfenster zeigt synchron, was gerade auf dem Fernseher läuft.

**Liedaufbau:** Bei Dateien analysiert VisualTV vor dem Abspielen das ganze Lied (dauert ca. ½ s,
wird zwischengespeichert): ruhige Teile, Spannungsaufbau, Drops und einzelne Akzente.
- *Ruhige Teile* (Intro, Breakdown mit Gesang, Ausklang) sehen ruhig aus: gedämpfte Reaktionen, nur
  deutliche Schläge zählen als Beat. Ein einzelner Basseinsatz oder ein Instrument, das einsetzt, wird als
  *Akzent* gezeigt (Lichtwelle, voller Beat für den Effekt).
- *Spannungsaufbau* vor einem Drop: die Farben werden blasser, das Bild rückt langsam heran, die Beats
  pulsieren immer stärker; Tunnel und Hyperraum werden schneller, beim Vulkan glüht der Krater und der
  Boden bebt, der Pulsar lädt sich auf, die Würfelwand zittert, in der Wüste frischt der Wind auf, am DJ-Pult
  gehen die Hände hoch, in der Neon-Stadt flackert der Strom – bis genau zum Einschlag.
- *Drop-Arten*: kurze Pausen im Groove (Fills unter 4 s) bekommen nur ein leichtes Abdunkeln, ein
  *Break* die normale Inszenierung, der *große Drop* nach einem ruhigen Teil oder Aufbau die volle.

Pro Drop wird zufällig eine der aktivierten Inszenierungen gewählt: *Abdunkeln & Blitz* (Flashbang, klingt
im Tempo ab), *Effektwechsel* (harter Schnitt), *Schockwelle* (Zoom-Stoß), *Farbexplosion*
(neues Farbschema), *Entsättigen* (Pause in Schwarz-Weiß) und *Stroboskop* (standardmäßig aus,
max. 3 Blitze/s). Ein- und ausschaltbar im Optionsfenster unter „Drops“.

**Live-Quellen** (Internetradio, PC-Ton, Handy) kennt VisualTV nicht vorab: es analysiert die letzten
Minuten und schaut so weit voraus, wie es den Ton zurückhält – *Optionen → Visualisierungen →
Vorausschau bei Live-Quellen*: Radio 10 s (Standard; stört dort nicht), PC-Ton und Handy je 3 s
(mehr = bessere Drops, aber Bild und Ton kommen entsprechend später; 0 = minimal, intern 0,6 s).

**Sanfter Start** (*Optionen → Visualisierungen*, Standard 10 s, 0 = aus): Die ersten Sekunden jedes Streams
laufen mit geringerer Bildqualität, damit der Fernseher seinen Puffer füllt, ohne dass der Ton stottert. In dieser
Zeit kann das Bild etwas blockig sein. Mit Crossfade passiert das nur einmal am Anfang der Playlist.

`visualtv-viz --input song.mp3 --structure` zeigt den erkannten Liedaufbau, `--analyze` die Analyse pro Bild.

**Titel:** Interpret und Titel schweben bei jedem Lied Buchstabe für Buchstabe aus der Tiefe heran,
pulsieren im Beat und fliegen am Ende auf den Zuschauer zu – in 3D mit echter Tiefe.

**3D:** Für 3D-Fernseher rendert VisualTV jedes Auge mit eigener Kamera (echte Tiefe bei Bühne,
Röhre, Galaxie, Hyperraum; Tiefenebenen bei den übrigen Effekten). Format *Oben/Unten* (empfohlen
für passive Polfilter-TVs wie LG Cinema 3D: volle 1920 Pixel Breite pro Auge) oder *Nebeneinander*,
Tiefe einstellbar, max. 1080p. Der Stream trägt eine H.264-3D-Kennzeichnung (frame-packing SEI).

```bash
visualtv-viz --list                                    # Effekte
visualtv-viz --input song.mp3 --preset tunnel --bench 10   # Geschwindigkeitstest
visualtv play --viz fireworks song.mp3                # direkt auf den TV
visualtv play --viz stage --3d song.mp3               # in 3D (Oben/Unten)
```

## Demo-Video

`./demo-video.sh` erstellt ein Video, das alle Visualisierungen nacheinander zeigt. Jeder Effekt läuft zu
einem anderen Lied aus `assets-test/` (eigene Testmusik, wird nicht mitveröffentlicht; mit Unterordnern), Name und Beschreibung werden eingeblendet:

```bash
./demo-video.sh                          # MP4, 1080p, 20 s pro Effekt → dist/VisualTV-Demo-1080p.mp4
./demo-video.sh -f mkv --3d              # 3D (Oben/Unten) für 3D-Fernseher
./demo-video.sh -f avi -r 720 -s 10      # AVI (Xvid/MP3), 720p, 10 s pro Effekt
./demo-video.sh -f mpeg -e disco,orbs    # MPEG-2, nur bestimmte Effekte
```

Formate: `mp4`/`mkv` (H.264/AAC), `avi` (MPEG-4/MP3), `mpeg` (MPEG-2/MP2). Mit `--seed N` kommt dieselbe
Liedauswahl wieder, `-a ORDNER` nimmt andere Musik. `./demo-video.sh --help` zeigt alle Optionen.

## Cover, Karaoke, Lautstärke

- **Cover-Farben**: Farbschema „Cover-Farben“ – die Farben kommen aus dem Albumcover jedes Liedes
  (eingebettet oder `cover.jpg`/`folder.jpg`/`front.jpg`/`<Lied>.jpg` im Ordner).
- **Albumcover einblenden**: fliegt mit dem Titel aus der Tiefe heran, pulsiert im Beat.
- **Karaoke**: eine gleichnamige `.lrc`-Datei neben dem Lied (`[mm:ss.xx]Text`, auch erweitertes LRC)
  läuft synchron mit; die gesungene Zeile färbt sich ein, die nächste steht darunter.
  Fehlt sie, sucht VisualTV (abschaltbar) in der freien Datenbank **lrclib.net** nach Interpret + Titel
  (passende Liedlänge) und speichert den Text in `~/.cache/visualtv/lyrics/`. Ohne Treffer wird 7 Tage
  lang nicht erneut gefragt.
- **Liedinfos online** (*Visualisierung*, aus): für Lieder ohne Genre-Tag und für die Titel von
  Internetradios fragt VisualTV die freie Datenbank **MusicBrainz** nach korrektem Interpret/Titel, Album,
  Erscheinungsjahr und Genre (gesendet werden nur Interpret und Titel). Die Ergebnisse liegen in
  `~/.cache/visualtv/songinfo/` – jedes Lied wird nur einmal abgefragt, ohne Treffer 7 Tage lang nicht erneut.
  Die Tanzfläche tanzt dann zum Genre des Liedes; ein Genre-Tag in der Datei hat immer Vorrang, und eine
  eindeutige Klanganalyse (Lambada, Gitarrenwand, Ballade) wird von einem allgemeinen Online-Genre nicht
  überstimmt.
- **Lautstärkeausgleich** (*Einstellungen*): jedes Lied wird einmal nach EBU R128 gemessen
  (im Hintergrund, gespeichert in `~/.cache/visualtv/loudness.tsv`) und auf −16 LUFS gebracht
  (max. −12/+9 dB, Limiter gegen Übersteuern) – auch pro Lied innerhalb von Überblend-Sitzungen.

## Fotos: Drehen, Datum und Ort

Hochkant gespeicherte Handyfotos (EXIF-Ausrichtung) werden immer richtig herum gezeigt – solche JPEGs
gehen umgewandelt statt direkt an den Fernseher. Mit *Aufnahmedatum und Ort einblenden* (Optionen ›
Wiedergabe) steht unten links z. B. „12. Mai 2023 · Malcesine, Italien“: bei Einzelbildern eingebrannt,
in der Diashow pro Foto ein- und ausgeblendet. Den Ortsnamen zur GPS-Position schlägt VisualTV bei
OpenStreetMap nach (abschaltbar; dabei wird die Position des Fotos gesendet, höchstens eine Anfrage pro
Sekunde, Ergebnisse im Cache `places.tsv`).

## Diashow als Musikvideo

Startet man ein Bild, werden die folgenden Bilder der Playlist zu **einem Video** mit Hintergrundmusik
(*Optionen › Wiedergabe*, standardmäßig an): Ken-Burns-Schwenks und -Zooms, die im Beat leicht
pulsieren; nach dem Diashow-Intervall wechselt das Bild auf dem nächsten Beat – mit wechselnden
Übergängen (Überblenden, Schieben, Zoom, Kreis, Diagonale). Ein **Drop** in der Musik löst einen
„Einschlag“ aus (Blitz/Schockwelle je nach Drop-Einstellung, hartes Weiterschalten mit Zoom).
Hochformat-Fotos liegen auf einer unscharfen Kopie ihrer selbst statt zwischen schwarzen Balken.
Musik: alle Audiodateien der Playlist, ein Ordner oder keine – sie wird bis zum Ende der Diashow
wiederholt und überblendet, Titel fliegen wie bei den Visualisierungen ein. Auflösung, Titel und
Drop-Effekte kommen aus den Visualisierungs-Einstellungen. Ein einzelnes Bild wird normal angezeigt.

## Weiterschauen

Bei Filmen (länger als 5 min) merkt sich VisualTV alle 10 s die Position – ab der ersten Minute bis
kurz vor dem Abspann. Startet man den Film wieder, fragt es „Ab 1:02:13 fortsetzen?“; ohne Antwort
geht es nach 15 s automatisch weiter (5 s vor der Stelle). Ein dünner Balken in der Playlist zeigt,
wie weit ein Film geschaut ist. Zu Ende geschaute Filme werden vergessen.

## Optionen

Alle Einstellungen liegen im Optionsfenster (⚙ *Optionen …* im Hauptfenster oder Tray-Menü), in Tabs:
**Wiedergabe** (Diashow, Überblenden, Lautstärkeausgleich, Serienmodus, Weiterschauen),
**Video & Untertitel** (Echtzeit-Encoding, Encoder, Nachtmodus, Untertitel-Größe/-Position/-Automatik),
**Visualisierungen** (an/aus, Übersicht, Effekt-Einstellungen), **Netzwerk** (HTTP-Port, Firewall-Hinweis),
**Geräte** (gefundene Fernseher, Gelerntes je Gerät vergessen), **Cache** (Größe je Bereich, einzeln
leeren), **Allgemein** (Theme, Autostart), **Plugins** (siehe unten) und **Über** (Version, Autor, Lizenz,
verwendete Fremdsoftware). Das Hauptfenster behält einen
Schnellzugriff für Nachtmodus, Lautstärkeausgleich und Serienmodus. Änderungen gelten sofort.

## Sprachen

Die Oberfläche gibt es auf Deutsch, Englisch, Französisch, Spanisch, Italienisch, Polnisch, Russisch und Japanisch –
umschaltbar unter *Optionen › Allgemein › Sprache* (Standard: Systemsprache; gibt es sie nicht, Englisch). Die Texte
liegen als `language/<code>.json` mit festen Kennungen vor (`"main.btn.play_tip": "Play / pause (Space)"`), dazu
optional eine Flagge `language/<code>.png` (ohne zeigt die Auswahl einen Globus). Englisch ist die Grundsprache:
fehlt eine Übersetzung, erscheint der englische Text. Eine weitere Sprache: `en.json` kopieren, umbenennen
(z. B. `nl.json`), im `_meta`-Block den Namen eintragen und übersetzen – ohne Administratorrechte auch in
`~/.local/share/visualtv/language` bzw. `%APPDATA%\visualtv\language`. Plugins können eigene Sprachdateien
`<plugin-datei>.<code>.json` neben ihre Datei legen.

Liedtexte, Titel und Fotobeschriftungen in anderen Schriften (Japanisch, Russisch, Punjabi, …) zeigt die
Visualisierung mit einer passenden installierten Schrift an – pro Lied einmal gewählt; findet sich keine, bleibt
die Zeile leer statt Kästchen zu zeigen.

## Plugins

VisualTV lässt sich mit Plugins erweitern – Datei in den Plugin-Ordner legen, VisualTV neu starten, fertig:

- **eigene Plugins** (ohne Administratorrechte): `~/.local/share/visualtv/plugins` (Linux),
  `%APPDATA%\visualtv\plugins` (Windows)
- **mitgelieferte Plugins**: `plugins\` im Programmordner (Windows), `~/.local/lib/visualtv/plugins` (Linux)

Ein Plugin kann Visualisierungen, Themes, Audio-/Videofilter, Diashow-Übergänge, Fotofilter und
TV-Steuerungen enthalten, auch mehrere auf einmal. Im Optionsfenster unter **Plugins** stehen alle Plugins mit
Name, Version, Autor, E-Mail, Webseite, Veröffentlichungsdatum und Lizenz (soweit angegeben); Plugins und ihre
einzelnen Teile lassen sich dort an- und ausschalten und einstellen. Teile mit Reglern fürs Hauptfenster
bekommen dort einen Knopf unter den Wiedergabe-Knöpfen. Neuere VisualTV-Versionen laden auch ältere Plugins;
ein Plugin, das nicht passt, wird mit Begründung angezeigt statt geladen.

Mitgeliefert:

| Plugin | Inhalt |
|---|---|
| Formwelle | die Visualisierung „Formwelle“ |
| Klang | **Equalizer** (10 Bänder + Vorverstärkung, Regler im Hauptfenster), Lautheit angleichen, Stimmen betonen |
| Tempo | **Abspielgeschwindigkeit** 0,5×–2× für Videos und Musik wie beim VLC Media Player (Regler im Hauptfenster, Tonhöhe bleibt) |
| Bild | Videofilter: Schärfen, Kräftige Farben, Entrauschen |
| Zusatz-Themes | Themes „Sonnenuntergang“ und „Gletscher (hell)“ |
| Diashow-Extras | Übergänge Herz, Jalousie, Kacheln, Uhr; Fotofilter Schwarzweiß, Sepia, Vignette, warme Farben |
| HDMI-CEC | Ein-/Ausschalten eines per HDMI angeschlossenen Fernsehers mit `cec-client` |

Filter, Fotofilter und HDMI-CEC sind ausgeschaltet, bis man sie einschaltet: ein eingeschalteter Ton- oder
Bildfilter lässt VisualTV umwandeln, was er betrifft (MP3s werden dann nicht mehr direkt gesendet, Videos neu
kodiert). Die Tonfilter wirken auch beim Überblenden (auf die gemischten Songs) und bei Internetradio, PC-Ton
und Handy-Ton – dort ohne Geschwindigkeit, eine Live-Quelle kommt nicht schneller an. Eine Änderung an Equalizer
oder Geschwindigkeit startet die laufende Wiedergabe an derselben Stelle neu (Live-Quellen einfach neu).
Visualisierungen und Themes aus Plugins erscheinen bzw. verschwinden sofort in den Auswahllisten (ohne Neustart);
eine neu eingeschaltete Visualisierung kommt gleich in die Effekt-Auswahl, eine laufende Visualisierung am
Fernseher übernimmt die Änderung beim nächsten Titel.

Plugins selbst schreiben: Die Schnittstelle liegt in `sdk/`, die Anleitung `PLUGINS.md` dazu im Ordner `sdk/` der
Programmpakete und hier unter [docs/PLUGINS.md](docs/PLUGINS.md).

## Andere Fernseher (Gerätefähigkeiten)

VisualTV fragt jedes DLNA-Gerät nach seiner Formatliste (`GetProtocolInfo`) und spielt direkt ab, was es
dort nennt – z. B. MKV, HEVC, 4K, FLAC, AAC/M4A, OGG, WMA oder PNG bei neueren Samsung-, Sony-,
Panasonic- oder webOS-Geräten. Alles andere wird live umgewandelt. Weil diese Listen Codecs und
Auflösungen oft nur unvollständig angeben, gilt HEVC/4K nur bei eindeutigem Hinweis; bekannte
Eigenheiten (der MKV-Leser der LG-NetCast-Geräte ruckelt → wird umgepackt) sind fest hinterlegt.
Die erkannten Formate stehen in *Optionen › Geräte*.

## Mehrere Fernseher gleichzeitig

Der **＋-Knopf** neben der Fernseher-Auswahl schaltet weitere Fernseher dazu – z. B. Wohnzimmer und Küche.
Alle spielen dasselbe:

- **Ein Stream für alle:** Umwandeln, Visualisierung, Radio, PC-Ton und Bildschirm laufen nur *einmal*; jeder
  Fernseher bekommt exakt dieselben Daten. Das Format richtet sich nach dem, was *alle* Geräte abspielen können.
- **Synchron:** Alle laden den Titel zuerst und starten dann im selben Moment. Nach ein paar Sekunden misst
  VisualTV, wie weit jeder Fernseher ist (auf einige Hundertstel genau, obwohl die Geräte ihre Position nur in
  ganzen Sekunden melden), und hält die vorauslaufenden kurz an, bis alle auf etwa **0,1 s** gleichauf sind.
  Nach Pause oder Springen wird automatisch neu abgestimmt; *＋ › Jetzt synchronisieren* geht jederzeit.
- **Lernt mit:** Jedes Gerät braucht unterschiedlich lange vom Startbefehl bis zum Abspielen (der LG 55LA9659
  z. B. rund 4–5 s länger als ein PC-Player). VisualTV merkt sich das pro Gerät und gibt dem schnelleren beim
  nächsten Titel oder Sprung den Startbefehl entsprechend später – ab dem zweiten Titel starten die Geräte
  meist schon auf 0,2–1 s gleichauf, und die Korrektur ist nur noch ein kurzer Moment statt mehrerer Sekunden.
- **Bedienung:** Pause, Weiter, Stopp, Springen und Stumm gelten für alle; die Lautstärke regelt jeder Raum an
  seinem Fernseher selbst.

Für verschiedene Räume passt das gut. Stehen zwei Fernseher im selben Raum, kann man je nach Gerät noch ein
leichtes Echo hören, weil jeder Fernseher den Ton intern unterschiedlich verzögert.
Kommandozeile: `visualtv play --tv 192.168.1.30 --tv kueche datei.mkv` (`--tv` mehrmals).

## Fire TV Stick

*📺 Fire TV …* (Schnellzugriff, Tray-Menü) und der Reiter *Fire TV* der Handy-Fernbedienung steuern einen
Fire TV Stick per ADB: Steuerkreuz, OK/Zurück/Home/Menü, Medientasten, Apps per Klick (die installierten
werden automatisch erkannt: Prime Video, Netflix, YouTube, Disney+, Crunchyroll, ZDF, ARD …), **Texteingabe** fürs Suchfeld (Umlaute werden zu ae/oe/ue) und
eine Live-Vorschau (Netflix & Co. bleiben wegen Kopierschutz schwarz). Im Fenster geht auch die
Tastatur: Pfeile, Enter = OK, Esc = Zurück, Leertaste = Play/Pause, H = Home, M = Menü.
Einrichten: **Assistent** unter *Fire TV einrichten …* (Tray-Menü, *Optionen › Geräte*, oder automatisch,
wenn das Fernbedienungs-Fenster keinen nutzbaren Stick findet) – Schritt für Schritt mit Abbildungen:
Entwickleroptionen freischalten (Mein Fire TV › Info › 7× OK auf den Gerätenamen), ADB-Debugging an, diesen PC
am Fernseher zulassen (prüft live und geht von selbst weiter), SIMPLINK/HDMI-CEC (freiwillig, prüft live).
Am PC muss `adb` installiert sein (`sudo apt install adb`).

**SIMPLINK / HDMI-CEC:** Ist es an, liest VisualTV aus dem CEC-Protokoll des Sticks die Marke des Fernsehers und den
HDMI-Eingang (sendet dabei nichts an den Fernseher). Gibt es nur einen bekannten Fernseher dieser Marke und klappt
der Bildvergleich nicht, wird der Stick ihm zugeordnet („per CEC vermutet“). Der Stick wird
im Netz automatisch gefunden – auch mehrere.

**Welcher Stick steckt an welchem Fernseher?** VisualTV vergleicht das Bild des Sticks mit dem Bildschirmfoto
jedes Fernsehers, der eines liefern kann (LG NetCast, gekoppelt): stimmt es zweimal überein, steht im
Geräte-Tab „an [TV][LG]… (am Bild erkannt)“. Sticks an Fernsehern ohne Netzwerk erscheinen als „an einem
Fernseher ohne Netzwerk“ – samt dem, was der Fernseher laut HDMI kann (4K / Full HD). *Optionen › Geräte ›
Neu suchen* sucht Fernseher und Sticks gemeinsam; *Fire TV prüfen* wiederholt nur die Stick-Erkennung.
Der Fire-TV-Knopf folgt dem gewählten Fernseher: Fernseher mit Stick → Knopf steuert genau diesen Stick,
Fernseher ohne Stick → Knopf (und Handy-Reiter) ausgeblendet.
**Ohne ADB-Debugging** (oder um die Erkennung zu überstimmen): Stick im Geräte-Tab wählen › *Stick zuordnen …*
(oder Doppelklick) › Fernseher auswählen, „an einem Fernseher ohne Netzwerk“ oder wieder „Automatisch“.
Eine Zuordnung von Hand wird nie von der Bilderkennung überschrieben.

## Handy-Fernbedienung

Den **QR-Code** in *Optionen › Netzwerk* mit der Handy-Kamera scannen – die Seite öffnet sich und ist
gleich mit der PIN angemeldet. Oder im Handy-Browser (gleiches WLAN) die Adresse öffnen, z. B.
`http://192.168.1.20:52380/`, und die dort angezeigte PIN eingeben. (Der QR-Code nutzt `libqrencode`,
falls installiert.) „Zum Startbildschirm hinzufügen“
macht eine App daraus. Die Seite zeigt eine Live-Vorschau dessen, was der TV zeigt, und bietet Spulen,
Play/Pause/Stopp/Weiter, Lautstärke, Nachtmodus, die Playlist, Radio-Favoriten, PC-Ton, die Wahl des
Visualisierungs-Effekts (wirkt sofort) und den Power-Knopf. Nach 5 falschen PINs wird das Gerät eine
Minute gesperrt; *Neue PIN* meldet alle Handys ab. Abschaltbar in den Optionen.

## Fernseher ein- und ausschalten, Koppeln

Neben der Geräteauswahl erscheint ein **Power-Knopf**, wenn das Gerät per Netzwerk steuerbar ist:
- **LG NetCast** (2012/13, z. B. LA-Serie): Ausschalten über die Netzwerk-Fernbedienung (Port 8080).
  Einmalig **koppeln**: der Fernseher zeigt einen Code, den man eingibt (Optionen › Geräte › *Koppeln …*,
  oder einfach den Power-Knopf drücken). Danach geht es per Klick.
- **Panasonic Viera**: Ausschalten ohne Kopplung (ältere Modelle; ungetestet).
- **Einschalten** per **Wake-on-LAN** (die MAC-Adresse merkt sich VisualTV, solange das Gerät an ist).
  Viele Fernseher schalten im Standby das Netzwerk ab – dann hilft nur die Fernbedienung oder eine
  Menü-Option wie „Einschalten über LAN/WLAN“.
- LG webOS und Samsung werden erkannt, die Steuerung folgt.

Ist der Fernseher nicht erreichbar, sucht VisualTV alle 20 s leise nach ihm (z. B. nach einem Neustart, bei
dem sich sein Netzwerk-Port ändert).
Für Tests gibt es `visualtv remote <IP> detect | show-code | pair <code> | screenshot <datei> <code> | off <code> | wake`.

## Nachtmodus

Einstellungen oder Tray-Menü → *Nachtmodus*: Der Filmton wird komprimiert – leise Dialoge lauter,
Explosionen und laute Musik leiser (gemessen an einer Testfolge: Lautheitsspanne 10 → 4 LU). Bei
5.1/7.1-Ton wird beim Mischen auf Stereo der Mittenkanal (Sprache) betont. Umschalten im laufenden Film
startet ihn an derselben Stelle neu. Das Bild bleibt dabei verlustfrei, nur der Ton wird neu codiert.

## Externe Untertitel

Untertitel-Dateien neben dem Film werden automatisch gefunden: `Film.srt`, `Film.de.srt`,
`Film.German.forced.srt`, auch `.ass`, `.ssa`, `.vtt`. Sie erscheinen in der Untertitel-Auswahl als
„Deutsch · SRT (extern)“ und werden (abschaltbar) automatisch eingeblendet, solange man nichts anderes
wählt. Ältere deutsche `.srt` in Windows-1252 werden erkannt (Umlaute stimmen). Größe und Position
einfacher Untertitel (SRT/VTT) lassen sich in den Einstellungen ändern; ASS-Untertitel behalten ihr
eigenes Aussehen.

## Kapitel

Haben MKV- oder MP4-Dateien Kapitel, erscheinen sie als leuchtende Marken (◆) im Filmstreifen. Fährt
man mit der Maus in die Nähe einer Marke, rastet sie auf den Kapitelanfang ein – ein Klick springt
genau dorthin. Die Vorschau-Blase zeigt den Kapitelnamen, neben der Zeit steht das aktuelle Kapitel
(„◆ 3/12 · Verfolgungsjagd“). Unbenannte Kapitel heißen „Kapitel N“.

## Serienmodus

Erkennt Folgen am Dateinamen (`Serie.S01E02.mkv`, `s1e2`, `1x02`; bei Namen wie `s01e01.mkv` zählt der
Ordner als Serienname). Nach einer Folge läuft automatisch die nächste – auch wenn sie nicht in der
Playlist steht, und auch aus dem Nachbarordner der nächsten Staffel („Staffel 2“, „Season 02“ …).
Die Ton- und Untertitelwahl gilt für die ganze Staffel (nach Spurname bzw. Sprache) und bleibt gespeichert.
Abschaltbar in den Einstellungen.

## Bildschirm spiegeln

Knopf *Bildschirm spiegeln* über der Playlist, Tray-Menü › *Bildschirm spiegeln › mit Ton / ohne Ton*,
die Handy-Fernbedienung oder `visualtv-gui --mirror`. Zwei Wege (*Optionen › Video & Untertitel › Weg*):

- **Miracast** (Standard, wenn möglich): eigener Miracast-Sender (`visualtv-miracast`) – Wi-Fi Direct über
  NetworkManager, Wi-Fi-Display-Steuerprotokoll (RTSP), Bild als H.264 über RTP. Verzögerung **ca. 1–1,5 s**.
  Braucht eine WLAN-Karte mit Wi-Fi Direct (das WLAN muss nicht verbunden sein). Der Fernseher fragt beim
  Verbinden evtl. „Verbindung zulassen?“ – bitte bestätigen.
- **DLNA** (geht immer, auch per Kabel): der Bildschirm als Live-Video, Verzögerung **ca. 7 s** (gemessen
  am LG 55LA9659: der Fernseher puffert selbst ~5 s; der Encoder arbeitet ohne Vorausschau).

Im Modus *Automatisch* wird auf DLNA ausgewichen, wenn der Fernseher per Wi-Fi Direct nicht zu finden ist.
Beim ersten Mal fragt der Desktop, welcher Bildschirm geteilt wird; die Freigabe wird gemerkt
(`~/.config/visualtv/screencast.token`). Ton ein/aus: *Optionen › Video & Untertitel*. Stopp (App, Tray,
Medientaste, Handy) beendet auch Miracast sauber.

Am Fernseher heißt der PC bei Wi-Fi Direct zunächst „[No Name]“ (NetworkManager setzt keinen Namen). Einen
Namen gibt (als root, dauerhaft): `extras/visualtv-p2p-name` + `extras/visualtv-p2p-name.service`:

```bash
sudo install -m 0755 extras/visualtv-p2p-name /usr/local/sbin/
sudo install -m 0644 extras/visualtv-p2p-name.service /etc/systemd/system/
sudo systemctl daemon-reload && sudo systemctl enable --now visualtv-p2p-name.service
```

Technik: xdg-desktop-portal + PipeWire (`visualtv-capture`, gebaut mit `libpipewire-0.3-dev`).

## Handy-Ton per Bluetooth

*Optionen › Netzwerk › Handy-Ton (Bluetooth)*: der PC wird zum Bluetooth-Lautsprecher. Was das Handy
abspielt (Musik, Podcasts, jede App), geht an den Fernseher – mit Visualisierung –, Handy **und** PC
bleiben stumm (VisualTV leitet den Bluetooth-Ton auf einen eigenen, stillen Ausgang „VisualTV-Handy“ und
nimmt ihn dort ab). Mit *Automatisch auf den Fernseher* startet die Wiedergabe, sobald das Handy spielt,
und endet 15 s nach dem Pausieren. Wer selbst stoppt, wird erst beim nächsten Abspielen wieder
automatisch verbunden; ein Film o. Ä. von VisualTV wird nicht verdrängt.

Koppeln: *Handy koppeln …* (Optionen oder Tray-Menü) macht den PC 3 Minuten sichtbar; nur in dieser Zeit
nimmt VisualTV Kopplungen an. Tipp für Android: in den Bluetooth-Einstellungen des PCs „Anrufe“
ausschalten – sonst wählt das Handy manchmal den Telefon-Modus (Mono, 16 kHz) statt Musik.
Verzögerung wie beim PC-Ton (einige Sekunden – für Musik egal, für Videos auf dem Handy zu viel).

## Internetradio und PC-Ton

- **Internetradio** (Radio-Knopf über der Playlist oder Tray-Menü): Sender suchen (Verzeichnis
  radio-browser.info, leer = beliebteste in Deutschland), Favoriten (★), eigene Stream-URLs.
  Läuft mit der Musik-Visualisierung; der Sendername fliegt als Titel ein.
  Radio-Playlisten (`.m3u` mit `http…`-Zeilen und `#EXTINF`-Namen) lassen sich laden und speichern.
  Sendet der Stream Titel (ICY-Metadaten, fast alle Sender), zeigt VisualTV das laufende Lied im Fenster, im
  Tray-Tooltip und für die Medientasten (MPRIS); mit Visualisierung wird jeder neue Titel auf dem Fernseher
  eingeblendet – zeitgleich mit dem Ton, also nach dem Live-Vorlauf. Das Genre des Senders wird bewusst nicht
  genutzt (Sender spielen gemischt, z. B. wegen Quoten), sondern nur das des einzelnen Liedes (*Liedinfos online*).
- **PC-Ton auf den TV** (Monitor-Knopf): alles, was der PC gerade abspielt (YouTube, Spiele, …),
  wird von der Standard-Audioausgabe mitgeschnitten und auf den TV gestreamt – mit Visualisierung.
  Verzögerung ca. 7–10 s (der Fernseher puffert selbst ~5 s); am besten die PC-Lautsprecher stumm schalten (Echo).
- Kommandozeile: `visualtv-gui --play https://…/stream.mp3` bzw. `visualtv-gui --play pulse:default`.
- Live-Quellen lassen sich nicht spulen und laufen, bis man stoppt.

## Überblenden (Crossfade)

*Einstellungen → Überblenden (Musik)* (aus bis 12 s, Standard 5 s): Folgen in der Playlist mehrere
Musikdateien aufeinander, laufen sie als **ein durchgehender Stream** (bis 50 Titel) und gehen
ineinander über – sonst entstünde bei jedem Wechsel eine Ladepause des Fernsehers. Unterschiedliche
Abtastraten, Bittiefen und Kanalzahlen werden dabei angeglichen (44,1 kHz Stereo; Mono wird verteilt,
5.1/7.1 heruntergemischt). Mit Visualisierung läuft auch das Bild nahtlos weiter, der Titel wird bei
jedem Lied eingeblendet. Playlist, Zeitleiste und Medientasten folgen dem jeweils aktuellen Lied;
Weiter/Zurück/Spulen starten die Sitzung am gewählten Lied neu.

## Tonspuren & Untertitel

Bei Videos mit mehreren Tonspuren oder Untertiteln erscheinen unter dem Titel zwei Auswahllisten.
Die Wahl wird pro Datei gemerkt; der Wechsel setzt an der aktuellen Stelle fort. Untertitel werden
ins Bild eingebrannt (Text-Untertitel ASS/SRT inkl. eingebetteter Schriften, Bild-Untertitel PGS/DVD
per Overlay) – dafür wird live transkodiert. Kommandozeile: `visualtv play --audio 2 --sub 1 film.mkv`.

## Formate / Echtzeit-Encoding

| Fall | Was passiert |
|------|--------------|
| H.264 ≤ 1080p (8 bit), MPEG-2/4 in MP4/AVI/TS mit AAC/MP3/AC3 | direkt, spulbar |
| MKV (sonst kompatibel) | verlustfrei nach MPEG-TS umverpackt – der MKV-Leser des TVs stockt und zeigt eingebettete ASS-Untertitel fehlerhaft |
| Video passt, Ton/Container nicht (DTS, Opus, WebM …) | Remux live: Bild kopiert, Ton → AAC |
| HEVC, VP9, AV1, 10 bit, 4K … | Live-Transkodierung → H.264/AAC (MPEG-TS) |
| JPEG ≤ 1920×1080 | direkt |
| PNG, WebP, AVIF, HEIC, große JPEGs | einmalig → JPEG (Cache `~/.cache/visualtv`) |
| Musik | Visualisierung (Standard) · ohne Visualisierung: MP3/WAV direkt, Rest → MP3 live |

Bei Live-Streams startet Spulen den Stream an der neuen Position neu. ffmpeg-Fehler landen in
`~/.cache/visualtv/ffmpeg.log`.

## Video-Encoder (NVENC, Intel/AMD, CPU)

*Einstellungen → Video-Encoder*: **Automatisch** nutzt den Encoder-Chip einer NVIDIA-Grafikkarte
(NVENC, getrennt von den Recheneinheiten – spart beim Live-Umwandeln von Videos rund 5 CPU-Kerne),
wenn mindestens 1,5 GB Grafikspeicher frei sind; sonst x264 auf der CPU, damit z. B. ein laufendes
ML-Training nicht gestört wird. Für 3D wird immer x264 genommen, weil nur x264 die Kennzeichnung für
die automatische 3D-Umschaltung schreibt. Vor jedem Stream prüft ein Test mit 3 Bildern und den
echten Einstellungen, ob NVENC gerade funktioniert (2 min zwischengespeichert) – sonst automatisch
x264. *NVIDIA NVENC* erzwingt die GPU (ohne Speichergrenze), *CPU (x264)* die CPU.

Ohne nutzbare NVIDIA-Karte nimmt *Automatisch* den Grafikchip im Prozessor: Intel Quick Sync, unter Linux per VAAPI
auch AMD. Er wird vor dem Stream genauso getestet; klappt er nicht, kodiert die CPU. *Intel/AMD-Grafik im Prozessor*
überspringt NVENC. Unter Linux braucht Intel dafür den VAAPI-Treiber (Ubuntu/Debian: `intel-media-va-driver`).

**Langsame Rechner:** Kommt der PC beim Zeichnen einer Visualisierung nicht nach, rechnet VisualTV die Effekte
automatisch kleiner (bis 40 %) und vergrößert sie, zuletzt auch mit weniger verschiedenen Bildern pro Sekunde. Titel,
Cover und Songtexte bleiben scharf. Ist wieder Luft, geht die Qualität von selbst hoch.

## Netzwerk

Der Fernseher holt die Dateien per HTTP vom PC (Port **52380/TCP**). Falls die Firewall blockt:
`sudo ufw allow from 192.168.1.0/24 to any port 52380 proto tcp` (Netz anpassen, z. B. `10.0.0.0/8`).
Kommt ein Titel zwar an, wird aber nie abgeholt, meldet VisualTV das nach ein paar Sekunden
(„… holt den Stream nicht ab“) – dann blockiert die Firewall, ein VPN oder das Firmennetz den Weg Fernseher → PC.

**Gerätesuche:** VisualTV fragt per SSDP-Multicast auf *allen* Netzwerkkarten gleichzeitig (LAN, WLAN, VPN,
Docker …) – der Adressbereich (192.168.x.x, 172.16–31.x.x, 10.x.x.x) ist egal. Nicht gefunden werden
Fernseher in einem anderen Subnetz/VLAN, im Gäste-WLAN mit Client-Trennung oder wenn das Netz Multicast filtert.

**Fernseher per IP (Büro, anderes Subnetz, VPN):** *Optionen → Geräte → „IP-Gerät hinzufügen …“* –
IP-Adresse oder Name eingeben (z. B. `10.20.3.41`, `tv-konferenz.firma.local`, auch `IP:Port`). VisualTV fragt
das Gerät direkt an, merkt es sich und fragt es künftig bei jeder Suche mit ab („per IP“ in der Geräteliste,
„IP-Eintrag entfernen“ löscht es wieder). Auf der Kommandozeile geht dasselbe mit `--tv 10.20.3.41`.
Nötig ist nur, dass PC und Fernseher sich gegenseitig per IP erreichen (TV → PC auf Port 52380).

**IPv6:** wird nicht unterstützt – DLNA-Fernseher arbeiten praktisch nur mit IPv4.

## Kommandozeile

```bash
visualtv discover
visualtv info  datei.mkv         # zeigt: direkt / remux / transkodieren und warum
visualtv play  [--tv IP|Name] datei|ordner …   # IP/Hostname: direkt, ohne Netzwerksuche
visualtv stop
visualtv plugins                 # gefundene Plugins, ihre Teile, Einstellungen und Plugin-Ordner
```

## Aufbau

- `src/` – Kern ohne Qt: SSDP-Suche, UPnP/SOAP-Steuerung (`renderer`), Medienanalyse mit ffprobe
  (`media`), HTTP-Server mit Range-Requests und ffmpeg-Live-Streams (`http_server`).
- `gui/` – Qt6: `controller` (eigener Thread, Playlist-Logik), `mainwindow`, eigene Widgets
  (`widgets`: Filmstreifen-Zeitleiste, Retro-TV, Glow-Buttons, Lautstärke-Regler, animierter Hintergrund),
  `theme` (Themes), `mpris` (Medientasten), `vizdialog`/`vizrunner` (Optionen + Live-Vorschau).
- `src/viz/` – Visualisierung ohne Qt: `analyzer` (FFT/Beat), `canvas` (Software-Rendering),
  `effects`, `engine` (Wechsel + Überblendung), `viz_main` (`visualtv-viz`).
- `handbuch/` – Handbuch mit Screenshots (`make_html.py` macht daraus `Handbuch.html` für die Release-Pakete).
- `sdk/` – Plugin-Schnittstelle (C) und C++-Komfortschicht; `src/plugins` lädt Plugins, `plugins/` enthält
  die mitgelieferten, `gui/pluginui` den Plugins-Tab und die Plugin-Knöpfe im Hauptfenster.

## Lizenz

VisualTV steht unter der [Apache License 2.0](LICENSE), © 2026 Patrick Baumgartner. Nutzen, verändern und
weitergeben ist erlaubt, auch kommerziell – der Urhebervermerk und die [NOTICE](NOTICE)-Datei müssen dabei in jeder
Kopie und jeder Abwandlung erhalten bleiben und dort angezeigt werden, wo Hinweise auf Fremdsoftware üblich sind.

Fremdsoftware: Qt 6 (LGPL v3, dynamisch eingebunden und austauschbar – das Windows-Paket legt die Qt-DLLs mit
LGPL-/GPL-Text und Link zum Qt-Quellcode im Ordner `licenses` bei), FFmpeg und adb als eigenständige Programme, die aufgerufen
und nicht eingebunden werden (FFmpeg wird nicht mitgeliefert: Fehlt es, bietet VisualTV beim Start an, es
einzurichten – nach Zustimmung zu seiner Lizenz; unter Windows per Download, unter Linux über die Paketverwaltung;
adb liegt dem Windows-Paket mit Lizenztext bei), PipeWire (MIT) und optional libqrencode (LGPL 2.1). Übersicht im Optionsfenster unter **Über**.
Genannte Marken (LG, Panasonic, Fire TV …) gehören ihren Inhabern; VisualTV ist kein Produkt dieser Hersteller.
