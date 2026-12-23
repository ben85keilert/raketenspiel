# Raketenspiel – Triff die Sonne

Ein Browserspiel: Im inneren Sonnensystem (Sonne, Merkur, Venus, Erde, Mars) startet eine
Rakete von der Erde. Du bestimmst Schub und Richtung. Das Ziel ist, die Rakete in die Sonne
zu steuern – und dabei zu sehen, warum das Naheliegende nicht klappt: Wer direkt auf die
Sonne zielt, fliegt an ihr vorbei.

Es gibt drei Stufen:

| Stufe | Für wen | Was anders ist |
|---|---|---|
| **Entdecker** | zum Einstieg, etwa ab 10 Jahren | Spielmaßstab, Steuern mit den Pfeiltasten, Tank wird nie leer, Landehilfe |
| **Pilot** | wer die Steuerung kann | Spielmaßstab, begrenzter Tank (wird bei jeder Landung gefüllt), Landen von Hand |
| **Profi** | wer es genau wissen will | echter Maßstab, echte Zeiten, alle Messwerte – das ursprüngliche Spiel |

![Anflug auf den Mond im Spielmaßstab](docs/screenshot-kinder.png)

![Vorbeiflug an der Sonne in der Stufe Profi](docs/screenshot.png)

Die Physik rechnet ein C++-Kern, der nach WebAssembly übersetzt ist. JavaScript zeichnet nur
und nimmt die Eingaben entgegen.

## Spielen

`docs/index.html` im Browser öffnen (Doppelklick genügt, es braucht keinen Server und kein
Bauen). Wer lieber einen lokalen Server nimmt: `make serve`, dann <http://localhost:8000>.

Die Stufe wählst du oben links; sie bleibt im Browser gemerkt, ebenso die Stempel im
Reisepass und die Stummschaltung (`localStorage`, es wird nichts übertragen).

### Entdecker und Pilot

| Taste | Wirkung |
|---|---|
| `↑` oder Leertaste | Schub, solange die Taste gedrückt ist |
| `↓` | sanfter Schub (35 %) zum genauen Steuern |
| `←` `→` | Rakete drehen, solange die Taste gedrückt ist |
| `1` `2` `3` `4` | Nase ausrichten: zur Sonne, gegen die Flugrichtung (bremsen), in Flugrichtung (schneller), frei |
| `L` | Landehilfe (nur Entdecker): bremst und setzt selbst auf |
| `,` `.` | Zeit langsamer/schneller (×½ bis ×8) |
| `P` | Pause |
| `R`, `N` | zurück zum letzten Landeplatz, ganz von vorn |
| `+` `−`, Mausrad | Zoom |
| `F` | Ansicht wechseln: automatisch oder ganzes Sonnensystem |
| `M` | Ton an/aus |

Auf Geräten ohne Tastatur erscheinen vier runde Knöpfe zum Drehen und für den Schub.

- **Landen**: Die Rakete landet, wenn sie langsam genug aufsetzt – gemessen gegenüber dem Boden,
  der sich mit dem Planeten dreht. Entdecker dürfen mit bis zu 35 % der Fluchtgeschwindigkeit
  des Körpers aufsetzen und in jeder Lage, Piloten mit höchstens 15 % und mit dem Heck voran
  (Nase höchstens rund 45° aus der Senkrechten). Sonst ist es eine Bruchlandung; `R` setzt die
  Rakete auf den letzten Landeplatz zurück. Nach der Landung gibt es eine Karte mit Fakten zum
  Körper, und es geht mit Schub von dort weiter.
- **Reisepass**: zehn Stempel – Abheben, eine volle Runde um einen Körper, Landungen auf Mond,
  Mars, Venus und Merkur, Heimkehr zur Erde, Schwung holen an einem Planeten, die Sonne
  treffen, das Sonnensystem verlassen.
- **Bordcomputer**: erklärt in Sprechblasen, was gerade passiert (Schwerefeld verlassen,
  Anflug, leerer Tank, zu langsam zum Entkommen).
- **Anzeigen**: Tank, Tempo, Höhe und ein Balken „Fluchttempo Sonne“. Der blaue Pfeil an der
  Rakete zeigt zu dem Körper, dessen Schwerkraft die Bahn gerade lenkt (in einem
  Einflussbereich der Körper selbst, auch wenn die Sonne dort stärker zieht: Sie zieht an
  Rakete und Körper gleich). Die gestrichelte Linie
  ist die Bahn ohne weiteren Schub; sie wird grün, wenn sie in die Sonne führt oder sanft
  genug auf einem Körper endet, und rot bei einer Bruchlandung. Alle Messwerte der Stufe
  Profi stehen hinter „Für Neugierige“.
- **Sonnensystem verlassen**: Wer den Rand der Karte (3 AE) schneller als die dortige
  Fluchtgeschwindigkeit überquert, ist entkommen. Wer langsamer ist, fliegt weiter und wird
  von der Sonne zurückgeholt.

### Profi

| Taste | Wirkung |
|---|---|
| Leertaste | Triebwerk an/aus |
| `1` `2` `3` `4` | Schubrichtung: zur Sonne, retrograd, prograd, manuell |
| `←` `→` | im manuellen Modus drehen, solange die Taste gedrückt ist (mit Umschalt schneller) |
| `↑` `↓` | Schubhebel |
| `,` `.` | Zeitraffer langsamer/schneller (1× bis 10 000 000×) |
| `P`, `R` oder `N` | Pause, Neustart |
| `+` `−`, Mausrad | Zoom |
| `F` | Bildmitte wechseln: Sonne, Erde, Rakete |
| `M` | Ton an/aus |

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

Im Spielmaßstab ist es dasselbe (ebenfalls aus `make test`): Mit „Zur Sonne“ und dem ganzen
Geschwindigkeitsvorrat von 30 km/s fliegt die Rakete in 0,486 AE an der Sonne vorbei. Mit
„Bremsen“ trifft sie nach 67,9 Tagen und 29,5 km/s. Zum Verlassen des Sonnensystems fehlen
einer Rakete, die mit der Erde mitfliegt, dagegen nur 12,3 km/s: Die Fluchtgeschwindigkeit
bei 1 AE ist 42,1 km/s, die Erde hat schon 29,8 km/s. Die Sonne zu treffen ist also teurer,
als ihr zu entkommen.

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
die Planeten stören einander nicht, die Bahnelemente bleiben fest. Keine Atmosphäre. In der
Stufe Profi steht die Erde für den Schwerpunkt von Erde und Mond, es gibt dort keinen Mond
und keine Erddrehung.

### Der Spielmaßstab (Entdecker und Pilot)

Im echten Maßstab misst die Erde ein Vierzigtausendstel der Bildbreite, wenn das innere
Sonnensystem ins Bild passt (eigene Rechnung: 12 742 km gegen 3,5 AE), und ein Flug dauert
Monate. Darum ist für die beiden Kinderstufen einiges
verändert. Unverändert bleiben die Bahnen der Planeten um die Sonne, ihre Umlaufzeiten und
Bahngeschwindigkeiten und die Fluchtgeschwindigkeiten an den Oberflächen.

| Größe | echt | im Spiel |
|---|---|---|
| Radius von Planeten und Mond | Erde 6371 km | 300-fach: Erde 1,91 Mio. km |
| Masse von Planeten und Mond (für die Schwerkraft auf die Rakete) | | 300-fach |
| Fluchtgeschwindigkeit an der Oberfläche | Merkur 4,25, Venus 10,36, Erde 11,19, Mars 5,03, Mond 2,38 km/s | gleich |
| Schwerebeschleunigung an der Oberfläche | Erde 9,8 m/s² | 1/300: Erde 0,033 m/s² |
| Sonnenradius | 695 700 km | 0,05 AE = 7,48 Mio. km (knapp 11-fach) |
| Abstand Mond–Erde | 384 400 km = 60 Erdradien | 3,2 Erdradien, Kreisbahn, Umlauf 100 Tage |
| Drehung | Erde 23,9 h, Mars 24,6 h, Merkur 58,6 d, Venus 243 d rückwärts | Erde 70 d, Mars 72 d, Merkur 420 d, Venus 700 d rückwärts |
| Zeit | | 1 s Spielzeit ≙ 7 Stunden nahe einem Körper, 3,5 Tage unterwegs und am Boden |

Radius und Masse wachsen um denselben Faktor, darum bleibt $v_\mathrm{Flucht} = \sqrt{2GM/R}$
gleich, und die Schwerebeschleunigung $GM/R^2$ sinkt auf ein Dreihundertstel. Die
Fluchtgeschwindigkeiten der Tabelle sind aus den GM-Werten und Radien unten gerechnet (eigene
Rechnung). Die Planeten laufen weiter mit ihrer echten Masse um die Sonne. Der Mond dreht
sich gebunden, zeigt der Erde also immer dieselbe Seite.

Die Drehung ist ein Kompromiss: Mit der echten Drehdauer wäre der Boden am Äquator der
300-fach vergrößerten Erde 139 km/s schnell (eigene Rechnung, $2\pi R/T$), weit über der
Fluchtgeschwindigkeit. Mit 70 Tagen sind es 2 km/s. Damit man die Drehung trotzdem sieht,
läuft die Zeit am Boden schnell. Der Startplatz dreht mit: Wer wartet, startet in eine andere
Richtung und bekommt die 2 km/s des Bodens mit.

Die Spielrakete wiegt 10 t, davon 6667 kg Treibstoff, hat 30 km/s Geschwindigkeitsvorrat und
einen Schub vom 2,5-Fachen ihres Startgewichts auf der Spielerde. Nahe an einem Körper zählt
dessen Schwerefeld als Bezug: „Bremsen“ und „Schneller“ richten sich dort nach der Bewegung
gegenüber dem Körper, und Bahn und Vorhersage werden relativ zu ihm gezeichnet. Die Grenze
ist der Einflussbereich $r = a \, (m/M)^{0{,}4}$; er reicht bei Merkur 1,5, Venus 3,3, Erde 4,7,
Mars 5,6 und beim Mond 2,0 Körperradien weit. Gerechnet wird trotzdem immer mit der
Schwerkraft aller Körper zugleich.

„Schwung holen“ zählt, wenn die Rakete aus dem freien Raum in den Einflussbereich eines
Körpers fliegt und ihn mit mindestens 1 km/s mehr Tempo um die Sonne wieder verlässt, ohne
dabei mehr als 0,3 km/s Schub einzusetzen. Im Test bringt ein Vorbeiflug auf der einen Seite
der Venus +4,4 km/s, auf der anderen −3,2 km/s.

Der Asteroidengürtel ist nur Kulisse, ohne Schwerkraft und ohne Zusammenstöße. Seine Lage
(2,15 bis 2,85 AE) ist aus dem Gedächtnis eingetragen und nicht nachgeschlagen; das
NASA-Faktenblatt zu den Asteroiden nennt keine Grenzen, nur einzelne Körper (Ceres 2,768 AE,
Vesta 2,362 AE), die in diesem Bereich liegen.

## Zahlenwerte

| Größe | Quelle |
|---|---|
| Bahnelemente der Planeten (a, e, mittlere Länge, Perihellänge) zu J2000 | JPL, [Approximate Positions of the Planets](https://ssd.jpl.nasa.gov/planets/approx_pos.html), Tabelle 1 |
| Astronomische Einheit, GM der Sonne und der Planeten (DE440) | JPL, [Astrodynamic Parameters](https://ssd.jpl.nasa.gov/astro_par.html) |
| Mittlere Radien der Planeten | JPL, [Planetary Physical Parameters](https://ssd.jpl.nasa.gov/planets/phys_par.html) |
| Sonnenradius 695 700 km | NASA, [Sun Fact Sheet](https://nssdc.gsfc.nasa.gov/planetary/factsheet/sunfact.html) |
| Mond: GM 4900 km³/s², Radius 1737,4 km, Abstand, Drehung, Temperaturen | NASA, [Moon Fact Sheet](https://nssdc.gsfc.nasa.gov/planetary/factsheet/moonfact.html) |
| Drehdauern der Planeten; Faktenkarten (Tageslänge, Schwerkraft, Temperatur, Luftdruck, Monde, Bahngeschwindigkeit) | NASA, [Planetary Fact Sheet](https://nssdc.gsfc.nasa.gov/planetary/factsheet/) |
| Faktenkarte Sonne (Temperaturen, Schwerkraft, Fluchtgeschwindigkeit) | NASA, Sun Fact Sheet (wie oben) |

Abgerufen am 23.12.2026. Auf den Faktenkarten ist nur umgerechnet: Stunden in Tage, Kelvin in
Grad Celsius, und die Anzeige einer Waage als 40 kg mal Schwerkraft durch 9,8 m/s². Dass auf
der Venus die Sonne im Westen aufgeht, ist eine Folgerung aus der rückläufigen Drehung, keine
Angabe des Faktenblatts.

Die Umlaufzeiten, gegen die `tests/test_sim.cpp` prüft (87,969, 224,701, 365,256 und
686,980 Tage), sind aus dem Gedächtnis eingetragen. Das Planetary Fact Sheet nennt gerundet
88,0, 224,7, 365,2 und 687,0 Tage; dazu passen sie.

## Bauen und Testen

Der Kern in `src/sim.cpp` nutzt keine Standardbibliothek (eigene Sinus-, Kosinus-,
Logarithmus- und Exponentialfunktion). Darum genügen `clang++` und `wasm-ld` (Paket `lld`), Emscripten ist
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
| `src/sim.h`, `src/sim.cpp` | Physikkern: beide Welten, Planetenbahnen, Rakete, Integrator, Landen, Landehilfe, Vorhersage |
| `docs/` | Das Spiel: `index.html`, `style.css`, `main.js`, das Modul `sim.wasm.js` |
| `docs/telemetry.js` | Feldnamen der Telemetrie, passend zu `struct Telemetry` in `src/sim.h` |
| `docs/facts.js` | Texte der Faktenkarten und des Reisepasses |
| `docs/sound.js` | Töne aus der Web Audio API (Triebwerk, Landung, Stempel), ohne Tondateien |
| `tests/test_sim.cpp` | Physiktests: Keplersche Gesetze, Integrator, Flüge, Spielmaßstab (Landen, Landehilfe, Umlauf, Flucht, Schwung holen) |
| `tests/test_wasm.js` | Prüft Schnittstelle und Verhalten des gebauten Moduls |
