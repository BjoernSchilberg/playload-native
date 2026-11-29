# put()-Abkürzung und Node 24 – Kurzdesign

Stand 2026-11-29, aus dem Brainstorming zur Geschwindigkeit auf dem Powkiddy RGB30.

## Ziel und Grund

Playload-Spiele sollen auf dem RGB30 flüssig laufen (60 fps = 16,6 ms pro Frame), ohne dass sich
das Verhalten der Engine ändert. Der Nutzer hat auf dem Gerät getestet: Minidius läuft mit Node 24
flüssig, Brake & Go ruckelt noch. Brake & Go ruft pro Frame etwa 265-mal `put()` mit je einem
Zeichen auf. Jeder Aufruf geht durch `Intl.Segmenter`, das auch mit JIT langsam ist (28 % der
Rechenzeit unter Node 24).

- **Ziele:** Brake & Go und ähnliche `put()`-lastige Spiele unter Node 24 auf dem RGB30 unter
  16,6 ms bringen. Die Abkürzung zusätzlich als kleinen, gemessenen Vorschlag an die
  Original-Engine (kitao/playload) geben.
- **Nicht-Ziele:** die 3D-Spiele (Cube Maze, Brumaria, rubble.). Ihre Zeit steckt im eigenen
  Spielcode, das bleibt eine eigene Frage.
- **Anti-Ziele:** jede Abweichung im Bild, in den Fehlermeldungen oder bei den Limits gegenüber der
  Original-Engine. Und ein Upstream-Vorschlag, der gegen die Leitlinien in `docs/design.md` von
  Playload verstößt: klein, lesbar, durch Messung begründet.

## Priorisierte Liste (abgestimmt)

| # | Ansatz | Gewinn auf dem RGB30 | Aufwand | Risiko für die Semantik | Upstream? |
|---|---|---|---|---|---|
| 1 | Node 24 statt Debian-Node 20 | engine-lastige Spiele −10–35 %, langsamster Frame oft halbiert; Minidius flüssig | klein | keins (dieselbe Engine) | nein |
| 2 | A: `put()`/`spr()` überspringen den Segmenter bei einfachem Text | Brake & Go 25,8 → 12,9 ms | klein | gering, Grenzfall durch Test abgesichert | **ja** |
| 3 | B: `put()` schreibt die geprüften Farben direkt | Brake & Go 12,9 → 10,4, Minidius 10,1 → 7,2 ms | klein | gering | nein (interner Schreibweg) |
| – | 3D-Spiele | nur mit vielfacher JS-Geschwindigkeit erreichbar | – | – | zurückgestellt |

Die Zahlen zu 2 und 3 stammen aus einem Wegwerf-Versuch mit Node 24 auf dem RGB30. Die
Frame-Prüfsummen waren identisch zur Original-Engine.

## Ansätze, die erwogen wurden

- **Nur im Player patchen:** schnell und ganz unter eigener Kontrolle, aber ein weiterer Patch, der
  bei Upstream-Änderungen brechen kann.
- **Nur upstream:** sauberste Lösung, aber Annahme und Zeitpunkt sind ungewiss (das Repo hatte noch
  nie ein Issue oder einen PR).
- **Gewählt: beides.** A und B kommen sofort als Build-Patches in `js/build.mjs`. A geht zusätzlich
  als Vorschlag an kitao. Wird A angenommen, entfällt der Player-Patch für A beim nächsten
  Submodul-Update.

## Entschiedenes

- **Regel für A:** Ist `str` genau ein UTF-16-Zeichen, das kein Surrogat ist, ist es ein einziges
  Segment. Sonst wird `\r\n` zu `\n` ersetzt. Liegen danach alle Zeichen unter U+0300 und bleibt kein
  `\r\n` übrig (`'\r\r\n'` wird zu `'\r\n'`), ist jedes Zeichen ein eigenes Segment. In allen anderen Fällen bleibt `Intl.Segmenter` zuständig. Unter
  U+0300 verbindet keine Graphem-Regel zwei Zeichen (dieselbe Annahme trifft schon
  `js/segmenter.js`). Fehler wie ein einzelnes `\r` entstehen weiter in `characterKey()`, also an
  derselben Stelle wie bisher.
- A gilt für `put()` und den mehrzeichigen Weg von `spr()`, über einen gemeinsamen Helfer.
- **B:** `put()` hat das Farbpaar schon geprüft und schreibt es über einen internen Weg an der Zelle
  (wie das vorhandene `CLEAR` für `cls()`), ohne `Array.from` im Setter. Die Zählung `version` für
  den Zeichenebenen-Cache bleibt erhalten.
- **Node 24 auf dem RGB30:** bleibt vorerst als Testeinrichtung in
  `/roms/ports/playload-nodetest/`. Wie es mit dem Port ausgeliefert wird, entscheidet der Nutzer
  später.
- **Upstream:** kommt erst, nachdem der Nutzer die Player-Version selbst auf dem RGB30 getestet
  hat. Dieser Umsetzungsschritt umfasst nur den Player. Danach folgt ein Issue auf Englisch bei
  kitao/playload, mit Messwerten und dem Angebot eines PR (Patch mit Test in
  `tests/engine.test.js`, Prettier/ESLint wie im Repo). Den Text sieht der Nutzer vor dem Absenden.
  Gesendet wird erst nach seinem Ja.

## Prüfung

- `tests/compare.sh 600 build/games/*`: dieselben Ergebnisse wie vorher (alle gleich bis auf die drei
  bekannten Ausnahmen).
- Ein neuer Test vergleicht die Segment-Regel für zufällige und Grenzfall-Strings mit
  `Intl.Segmenter`, darunter `\r`, `\r\n`, `\n`, Surrogate, U+02FF/U+0300 und Kombinationszeichen.
- `--bench 300` auf dem Desktop (QuickJS und Node) und auf dem RGB30 mit Node 24: Brake & Go,
  Minidius, Pac-Man.

## Dem Builder überlassen

Die genaue Form der Patches in `js/build.mjs` (jeder Patch muss genau einmal passen) und wo der
Segment-Test liegt.
