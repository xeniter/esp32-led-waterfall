# 2,4-GHz-Wasserfall auf dem 10x20-LED-Panel

Läuft direkt auf dem ESP32-C3 des Panels
[hackwinkel/10x20_LED_screen](https://github.com/hackwinkel/10x20_LED_screen).
Grundlage ist [ESP-SDR](https://github.com/ESPARGOS/esp-sdr) (GPL-3.0), das rohe
IQ-Daten aus dem WLAN-Modem liest. Es ist kein WLAN-Scan: Auch Bluetooth, Zigbee,
Funkmäuse und Mikrowellen sind sichtbar.

## Anzeige

Neueste Zeile oben, ältere wandern nach unten. Jede Spalte ist 8 MHz breit, das
sind genau acht 1-MHz-Bins einer 80-Punkte-FFT. Ab 60 ms pro Zeile
scrollt das Bild fließend in Bruchteilen einer LED (66 Bilder/s).

| Spalte | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| ab MHz | 2402 | 2410 | 2418 | 2426 | 2434 | 2442 | 2450 | 2458 | 2466 | 2474 |

WLAN-Kanal 1 liegt etwa auf Spalte 1–3, Kanal 6 auf 4–6, Kanal 11 auf 7–9.
Die Farbe zeigt den stärksten Moment der Zeile, 4 bis 36 dB über dem Schwarzpunkt.
Der liegt bei automatischem Gain auf dem Rauschen.

## Taster

| Taster | GPIO | kurz | lang (0,6 s) |
| --- | --- | --- | --- |
| links oben | 4 | Gain +3 | Gain steigt weiter |
| links unten | 3 | Gain -3 | Gain sinkt weiter |
| rechts oben | 6 | Helligkeit (4 Stufen) | Tempo: 15, 30, 60, 120, 500 ms pro Zeile |
| rechts unten | 7 | Farbschema | Gain wieder automatisch |

Beim Verstellen zeigt die linke Spalte 1,5 s lang den Gain als Balken: weiß heißt
manuell, grün automatisch.

Nach dem Einschalten gilt immer: Gain manuell 54, Helligkeit Stufe 3, 120 ms pro
Zeile, Farbschema Feuer. Ändern lässt sich das mit den `WF_DEFAULT_…`-Werten in
`main/waterfall/waterfall_c3.h`.

Im manuellen Modus bleibt der Schwarzpunkt stehen, mehr Gain macht das Bild also
heller. Am empfindlichsten ist der Empfänger etwa bei Stufe 57 bis 69. Ab etwa 75
übersteuert er. Eine Stufe entspricht ungefähr 1 dB, die Skala reicht bis 79.

Die Farben sind gammakorrigiert (2,2, `WF_GAMMA` in `main/waterfall/waterfall_core.h`).

## Variante: LED-Ring

Für einen ESP32-C3 SuperMini mit einem Ring aus 24 WS2812-LEDs: 5V an 5V, G an GND,
Pin 5 an DI. Das Band 2402 bis 2482 MHz liegt einmal rund um den Ring, gut 3 MHz pro LED. Es
beginnt bei der LED neben DI und läuft in Richtung DO. Gezeigt wird die
durchschnittliche Belegung, verglichen mit dem Rest des Bandes: aus oder dunkelrot
wenig, dann orange, gelb und weiß für den vollsten Bereich. WLAN-Kanal 1 liegt auf den
LEDs 1 bis 6, Kanal 6 auf 8 bis 14, Kanal 11 auf 16 bis 21.

Beim Einschalten zeigt ein Farbverlauf kurz den Anfang (rot) und das Ende (weiß).

Taster BOOT: kurz drücken ändert die Helligkeit (4 Stufen), 0,6 s halten die
Mittelungszeit (30, 60, 150 oder 600 ms). Nach dem Einschalten: Stufe 2, 60 ms, Gain
automatisch.

Bauen wie unten, aber mit `-B build-ring`, `-DSDKCONFIG=build-ring/sdkconfig` und
`sdkconfig.defaults.ring` statt `sdkconfig.defaults.waterfall`. Flashen mit
`BUILD=build-ring tools/flash_waterfall.sh`.

## Stromversorgung

Das Panel getrennt mit 5 V versorgen, nicht über den USB-Anschluss des ESP32-C3.
Ist R2 bestückt, kein USB-Kabel anschließen, solange das Netzteil steckt
(siehe Warnung im README des Panels).

## Bauen und flashen

ESP-IDF-Commit wie in `firmware-targets.json`, dann:

```sh
idf.py -B build-waterfall -DIDF_TARGET=esp32c3 \
  -DSDKCONFIG=build-waterfall/sdkconfig \
  -DSDKCONFIG_DEFAULTS="sdkconfig.defaults.esp32c3;sdkconfig.defaults.waterfall" build
idf.py -B build-waterfall -p /dev/ttyACM0 flash
```

## Fehlersuche

Beim Start erscheint 0,7 s lang ein Farbverlauf.

- **Kontrolle per USB:** `WF?` gibt Verstärkung und Bildinhalt aus, danach `RELEASE` senden.
- **Kein Farbverlauf:** LED-Versorgung oder Datenleitung prüfen.
- **Farbverlauf, danach dauerhaft schwarz:** Der Empfang liefert nichts. Board per
  USB mit [ESP-WebSDR](https://espargos.net/espsdr/app/) öffnen. Das funktioniert
  mit dieser Firmware weiterhin; der Wasserfall pausiert, bis der PC fünf
  Sekunden lang nichts mehr sendet.

## Grenzen

- Der C3 kann nicht gleichzeitig aufnehmen und rechnen. Er misst kurze
  Ausschnitte von 12 µs etwa einmal pro Millisekunde, einzelne Pakete fehlen also.
- An den Rändern (Spalte 1 und 10) dämpft das Analogfilter etwas. Signale knapp
  über 2482 MHz erscheinen in Spalte 1.
- Sehr starke Sender in der Nähe können kurz mehrere Spalten aufleuchten lassen,
  bis die Verstärkung nachgeregelt ist.
