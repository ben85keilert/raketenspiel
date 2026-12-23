# Raketenspiel – Triff die Sonne

Ein Browserspiel: Im inneren Sonnensystem (Sonne, Merkur, Venus, Erde, Mars) startet eine
Rakete von der Erde. Du bestimmst Schub und Richtung, der Treibstoff ist begrenzt. Das Ziel
ist, die Rakete in die Sonne zu steuern – und dabei zu sehen, warum das Naheliegende nicht
klappt: Wer direkt auf die Sonne zielt, fliegt an ihr vorbei.

![Vorbeiflug an der Sonne](docs/screenshot.png)

Die Physik rechnet ein C++-Kern, der nach WebAssembly übersetzt ist. JavaScript zeichnet nur
und nimmt die Eingaben entgegen.

## Spielen

`docs/index.html` im Browser öffnen (Doppelklick genügt, es braucht keinen Server und kein
Bauen). Wer lieber einen lokalen Server nimmt: `make serve`, dann <http://localhost:8000>.

| Taste | Wirkung |
|---|---|
| Leertaste | Triebwerk an/aus |
| `1` `2` `3` `4` | Schubrichtung: zur Sonne, retrograd, prograd, manuell |
| `←` `→` | Winkel im manuellen Modus (mit Umschalt in 10°-Schritten) |
| `↑` `↓` | Schubhebel |
| `,` `.` | Zeitraffer langsamer/schneller (1× bis 10 000 000×) |
| `P`, `R` | Pause, Neustart |
| `+` `−`, Mausrad | Zoom |
| `F` | Bildmitte wechseln: Sonne, Erde, Rakete |

Alles geht auch mit den Knöpfen links. Rechts stehen laufend Ort, Geschwindigkeit und
Beschleunigung der Rakete, dazu Schub, Treibstoff, Geschwindigkeitsvorrat (Δv) und der
Bahndrehimpuls. Die gestrichelte Linie ist die Vorhersage der Bahn ohne weiteren Schub.

Drei Raketen stehen zur Wahl. Alle wiegen beim Start 10 t (davon 9 t Treibstoff) und haben
300 kN Schub; sie unterscheiden sich im Geschwindigkeitsvorrat: 40, 150 und 1000 km/s. Das
sind Fantasiewerte, damit sich der Effekt ausprobieren lässt.

## Was das Spiel zeigt

Die Rakete steht auf der Erde und läuft mit ihr um die Sonne, mit rund 30 km/s quer zur
Richtung Sonne. Diese Geschwindigkeit bringt sie beim Start mit. Schub genau zur Sonne hin
hat kein Drehmoment um die Sonne, der Bahndrehimpuls $h = r \, v_\mathrm{quer}$ bleibt also
erhalten. Je kleiner der Abstand $r$ wird, desto größer wird die Quergeschwindigkeit, und die
Rakete schwingt an der Sonne vorbei.

Ergebnisse aus `make test` (Modus „Zur Sonne“, voller Schub, Start am Tag 9000 nach J2000):

| Geschwindigkeitsvorrat | kleinster Sonnenabstand | in Sonnenradien |
|---|---|---|
| 40 km/s | 0,4545 AE | 97,7 |
| 150 km/s | 0,1703 AE | 36,6 |
| 1000 km/s | 0,0291 AE | 6,3 |

Mehr Schub bringt die Rakete näher heran, aber nicht hinein. Eine Abschätzung (eigene
Rechnung, Erdanziehung vernachlässigt): Gibt man einem Körper auf einer Kreisbahn mit Radius
$r_0$ und Bahngeschwindigkeit $v_\mathrm{c}$ zusätzlich die Geschwindigkeit $v_\mathrm{r}$ zur
Sonne hin, dann hat seine neue Bahn die Exzentrizität $e = v_\mathrm{r} / v_\mathrm{c}$ und
das Perihel

$$r_\mathrm{p} = \frac{r_0}{1 + v_\mathrm{r} / v_\mathrm{c}} .$$

Für $r_\mathrm{p}$ gleich dem Sonnenradius (1/215 AE) wären das etwa 6400 km/s.

Der Weg in die Sonne führt über das Bremsen. Im Modus „Retrograd“ baut die Rakete die
Bahngeschwindigkeit ab und fällt dann von selbst hinein; im Test gelingt das mit 33,1 km/s
nach 65,7 Tagen. Es genügt sogar, im sonnenfernsten Punkt auf etwa 2,9 km/s abzubremsen
(eigene Rechnung aus der Vis-viva-Gleichung für ein Perihel am Sonnenrand): Wer das
Triebwerk rechtzeitig abschaltet, spart Treibstoff. Die Vorhersage rechts zeigt, ab wann die
Bahn die Sonne trifft.

## Das Modell

- **Planeten** laufen auf Kepler-Ellipsen mit der Sonne im Brennpunkt. Der Ort folgt aus der
  Kepler-Gleichung $E - e \sin E = M$ (Newton-Verfahren), die Umlaufzeit aus dem dritten
  Keplerschen Gesetz $n^2 a^3 = G (M_\odot + m)$. `make test` prüft alle drei Gesetze und
  vergleicht die Umlaufzeiten mit Literaturwerten.
- **Rakete**: Auf sie wirken die Schwerkraft der Sonne und der vier Planeten sowie der Schub.
  Die Masse nimmt mit dem Treibstoffverbrauch ab (Massenstrom = Schub / Ausströmgeschwindigkeit),
  die Beschleunigung steigt also während des Brennens. Integriert wird mit dem Verfahren von
  Dormand und Prince (5. Ordnung, Schrittweite nach Fehlerschätzung). Nahe an einem Körper
  werden die Schritte zusätzlich begrenzt, damit er nicht übersprungen wird.
- **Start**: Die Rakete steht dort auf der Erdoberfläche, wohin die Schubrichtung zeigt, und
  hebt ab, sobald der Schub ihr Gewicht übersteigt. Reicht er nicht, verbrennt sie am Boden
  Treibstoff.
- **Planetenstellung** zum heutigen Datum, aus den Bahnelementen zur Epoche J2000.

Vereinfachungen: alles in einer Ebene (Bahnneigungen weggelassen), die Sonne ruht im Ursprung,
die Planeten stören einander nicht, die Bahnelemente bleiben fest. Die Erde steht für den
Schwerpunkt von Erde und Mond, einen Mond gibt es nicht. Keine Atmosphäre, keine Erddrehung.

## Zahlenwerte

| Größe | Quelle |
|---|---|
| Bahnelemente der Planeten (a, e, mittlere Länge, Perihellänge) zu J2000 | JPL, [Approximate Positions of the Planets](https://ssd.jpl.nasa.gov/planets/approx_pos.html), Tabelle 1 |
| Astronomische Einheit, GM der Sonne und der Planeten (DE440) | JPL, [Astrodynamic Parameters](https://ssd.jpl.nasa.gov/astro_par.html) |
| Mittlere Radien der Planeten | JPL, [Planetary Physical Parameters](https://ssd.jpl.nasa.gov/planets/phys_par.html) |
| Sonnenradius 695 700 km | NASA, [Sun Fact Sheet](https://nssdc.gsfc.nasa.gov/planetary/factsheet/sunfact.html) |

Abgerufen am 23.12.2026. Die Umlaufzeiten, gegen die `tests/test_sim.cpp` prüft, sind die
siderischen Werte der NASA Planetary Fact Sheets, aus dem Gedächtnis eingetragen und nicht
erneut nachgeschlagen.

## Bauen und Testen

Der Kern in `src/sim.cpp` nutzt keine Standardbibliothek (eigene Sinus-, Kosinus- und
Logarithmusfunktion). Darum genügen `clang++` und `wasm-ld` (Paket `lld`), Emscripten ist
nicht nötig.

```sh
make          # baut docs/sim.wasm.js
make test     # Physiktests (nativ) und Test des WebAssembly-Moduls mit Node
make serve    # lokaler Webserver auf Port 8000
```

Das gebaute Modul liegt als `docs/sim.wasm.js` im Repo (Base64 in einer Skriptdatei), damit
das Spiel ohne Bauen und auch direkt von der Platte läuft. Nach einer Änderung an
`src/sim.cpp` muss `make` laufen und die Datei mit eingecheckt werden. Ohne `wasm-ld` läuft
immerhin `make test-native`.

## Aufbau

| Pfad | Inhalt |
|---|---|
| `src/sim.h`, `src/sim.cpp` | Physikkern: Planetenbahnen, Rakete, Integrator, Vorhersage |
| `docs/` | Das Spiel: `index.html`, `style.css`, `main.js`, das Modul `sim.wasm.js` |
| `docs/telemetry.js` | Feldnamen der Telemetrie, passend zu `struct Telemetry` in `src/sim.h` |
| `tests/test_sim.cpp` | Physiktests: Keplersche Gesetze, Integrator, Flüge |
| `tests/test_wasm.js` | Prüft Schnittstelle und Verhalten des gebauten Moduls |
