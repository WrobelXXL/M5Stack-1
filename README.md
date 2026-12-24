# Kameramonitor für M5Stack

Zeigt die Kameras eines Frigate-Servers auf einem M5Stack Basic v2.7.
Alle Geräte (M5Stack-1, M5Stack-2 …) bekommen dieses eine Programm. Es läuft auch
[im Browser](#im-browser), am PC und am Handy.

| Taste | Kamera-Ansicht | Einstellungen |
|---|---|---|
| links | vorherige Kamera | zurück |
| Mitte | Einstellungen | OK |
| rechts | nächste Kamera | weiter |

**Alle Kameras ausschalten:** In der Kamera-Ansicht die mittlere Taste 2 Sekunden halten, bis der rote
Kreis voll ist. Frigate nimmt dann nichts mehr auf und erkennt nichts mehr. Ein Druck auf die mittlere
Taste schaltet alles wieder ein. Startet Frigate neu, sind die Kameras ebenfalls wieder an.

**WLAN-Zeichen oben rechts:** drei Bögen = guter Empfang, zwei = mittel, nur der Punkt = schwach. Rot
durchgestrichen heißt: kein WLAN, oder Frigate antwortet nicht. Das letzte Bild bleibt solange stehen.

## Strom sparen

| Zeit ohne Tastendruck | was passiert |
|---|---|
| 30 Sekunden (einstellbar) | Display wird dunkel |
| 10 Sekunden später, auf Akku | Gerät schaltet sich ganz aus. Einschalten mit dem roten Knopf |
| 10 Sekunden später, am USB-Kabel | nur das Display geht aus, jede Taste weckt es |

**Roter Knopf:** einmal drücken schaltet ein, zweimal kurz hintereinander schaltet aus (nur ohne USB-Kabel).
Läuft das Gerät schon, startet ein einzelner oder langer Druck es nur neu. Auch beim Abziehen des Kabels kann es
neu starten, weil der Akku-Chip kurz braucht, um auf Akku umzuschalten.

Der erste Tastendruck macht nur das Display wieder hell. Ist der Ton an, bleibt das Gerät auch auf Akku
an und spielt bei dunklem Display weiter. Ausgeschaltet kommen keine Updates an, sie folgen nach dem
Einschalten. Die Zeit lässt sich in den Einstellungen auf Seite 2 unter „Ausschalten“ ändern
(15 oder 30 Sekunden, 1, 5, 15 Minuten oder Nie) und bleibt gespeichert. Dort lässt sich auch die Lautstärke
ändern (20 bis 100 %), und es steht dort die Version, z. B. `v3`.
Ein Druck darauf lässt den Raspi sofort nach einem Update suchen, sonst kommt es von selbst.

**Akku:** Der eingebaute hat nur 110 mAh und reicht für etwa 30 bis 40 Minuten Kamerabild. Für die
Tür daher eine kurze Zeit wählen (15 Sekunden) oder das Gerät dauerhaft an ein USB-Netzteil hängen. Auf Akku
ist das Display dunkler, das Gerät fragt seltener nach Bildern, und das Funkteil schläft dazwischen.
Der Akku-Chip meldet nur vier grobe Stufen, einen Sensor für Strom oder Spannung gibt es nicht. Die Prozente
dazwischen rechnet das Gerät aus seinem Verbrauch (Display, Prozessor, WLAN, Ton) und gleicht sie an jeder
Stufe mit dem Chip ab. Sie stimmen darum auch, wenn das Gerät mal mehr und mal weniger verbraucht.

## Programm ändern

1. In VS Code etwas ändern, z. B. `HELLIGKEIT` oder die Farben oben in `src/main.cpp`.
2. Auf `main` hochladen (commit + push).
3. GitHub baut das Programm, der [Verteiler](https://github.com/WrobelXXL/M5Stack-deploy)
   auf dem Raspi spielt es über WLAN auf alle Geräte auf. Sie zeigen dabei „Update wird installiert“.

Stürzt eine neue Version in den ersten 30 Sekunden ab, startet der M5Stack wieder die alte.
Hängt das Programm länger als 15 Sekunden, startet das Gerät neu und merkt sich die Stelle
(`http://<Adresse>/version`, Feld `haenger`).

Zum schnellen Ausprobieren ohne GitHub, mit USB-Kabel: `python -m platformio run -t upload`

## Zugangsdaten

Sie stehen **nicht** in diesem Repo und auch nicht in den Releases, sondern im Speicher des
M5Stack. Dorthin kommen sie beim ersten Aufspielen per USB:

1. Die Dateien aus `beispiel/` nach `include/` kopieren und ausfüllen.
   Git ignoriert sie dort, sie bleiben auf dem PC.
2. Einmal per USB aufspielen: `python -m platformio run -t upload`

Genauso geht es, wenn sich später ein Passwort ändert.

## Weiteres Gerät

1. In `include/geraet_daten.h` den Namen auf `M5Stack-2` ändern und einmal per USB aufspielen.
   Der Name wird wie die Zugangsdaten im Gerät gespeichert.
2. Das Gerät im Repo `M5Stack-deploy` eintragen (siehe dort).

## Im Browser

Jeder Push baut dasselbe Programm zusätzlich für Linux. Auf dem Raspi startet es
[M5Stack-API](https://github.com/WrobelXXL/M5Stack-API), angezeigt und bedient wird es über
[M5Stack-Web](https://github.com/WrobelXXL/M5Stack-Web). `src/` bleibt dafür unverändert: Der Ordner `web/`
ersetzt nur Bildschirm, Tasten, Lautsprecher, WLAN und Speicher. Benutzt `src/` eine neue Funktion der
M5Stack- oder Arduino-Bibliothek, muss sie auch in `web/ersatz/` stehen. Ausprobieren:
`docker build -f web/Dockerfile --output ziel .`

## Aufbau

`src/main.cpp` Bedienung · `akku` Ladestand in Prozent · `ui` Zeichnen · `frigate` Bilder · `ton` Live-Ton · `reolink` Licht,
Nachtsicht, Alarm · `zugang` gespeicherte Zugangsdaten · `fernupdate` Update über WLAN ·
`src/grafik.cpp` Icons und Schrift, erzeugt von `werkzeuge/erzeuge_grafik.py`

Fremde Teile: [Material Design Icons](https://pictogrammers.com/library/mdi/) (Apache 2.0),
[Inter](https://rsms.me/inter/) (OFL 1.1), AAC-Dekoder Helix aus
[arduino-libhelix](https://github.com/pschatzmann/arduino-libhelix) (`lib/helix-aac`, RPSL).
