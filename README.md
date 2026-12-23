# M5Stack-1 – Kameramonitor

Zeigt die Kameras eines Frigate-Servers auf einem M5Stack Basic v2.7.

| Taste | Kamera-Ansicht | Einstellungen |
|---|---|---|
| links | vorherige Kamera | zurück |
| Mitte | Einstellungen | OK |
| rechts | nächste Kamera | weiter |

## Programm ändern

1. In VS Code etwas ändern, z. B. `HELLIGKEIT` oder die Farben oben in `src/main.cpp`.
2. Auf `main` hochladen (commit + push).
3. GitHub baut das Programm, der [Verteiler](https://github.com/WrobelXXL/M5Stack-deploy)
   auf dem Raspi spielt es über WLAN auf. Der M5Stack zeigt dabei „Update wird installiert“.

Stürzt eine neue Version in den ersten 30 Sekunden ab, startet der M5Stack wieder die alte.

Zum schnellen Ausprobieren ohne GitHub, mit USB-Kabel: `python -m platformio run -t upload`

## Zugangsdaten

Sie stehen **nicht** in diesem Repo und auch nicht in den Releases, sondern im Speicher des
M5Stack. Dorthin kommen sie beim ersten Aufspielen per USB:

1. Die Dateien aus `beispiel/` nach `include/` kopieren und ausfüllen.
   Git ignoriert sie dort, sie bleiben auf dem PC.
2. Einmal per USB aufspielen: `python -m platformio run -t upload`

Genauso geht es, wenn sich später ein Passwort ändert.

## Weiteres Gerät (M5Stack-2 …)

1. Neues Repo `M5Stack-2` mit diesem Inhalt anlegen und in `include/geraet.h` den Namen ändern.
2. Zugangsdaten ausfüllen und einmal per USB aufspielen (siehe oben).
3. Das Gerät im Repo `M5Stack-deploy` in `geraete.json` eintragen.

## Aufbau

`src/main.cpp` Bedienung · `ui` Zeichnen · `frigate` Bilder · `ton` Live-Ton · `reolink` Licht,
Nachtsicht, Alarm · `zugang` gespeicherte Zugangsdaten · `fernupdate` Update über WLAN ·
`src/grafik.cpp` Icons und Schrift, erzeugt von `werkzeuge/erzeuge_grafik.py`

Fremde Teile: [Material Design Icons](https://pictogrammers.com/library/mdi/) (Apache 2.0),
[Inter](https://rsms.me/inter/) (OFL 1.1), AAC-Dekoder Helix aus
[arduino-libhelix](https://github.com/pschatzmann/arduino-libhelix) (`lib/helix-aac`, RPSL).
