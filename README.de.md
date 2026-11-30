# playload-native – für Linux und das RGB30

Ein kleiner Player, der [Playload](https://github.com/kitao/playload)-Spiele ohne Browser ausführt.
Er nutzt die **Original-Engine** (`src/engine/*.js`, nur beim Bündeln beschleunigt, siehe unten)
und zeigt sie über SDL2 an. Der AY-Soundchip ist eine 1:1-Portierung nach C.

*English version: [README.md](README.md)*

## Zwei JavaScript-Engines

- **QuickJS** ist eingebaut: startet sofort und läuft gleichmäßig, aber ohne JIT.
- **Node.js** (falls installiert): JIT, bei rechenintensiven Spielen 5–30× schneller.

Standard ist `--engine auto`: Jedes Spiel startet mit QuickJS. Braucht es mehr als 14 ms pro
Frame (zu langsam für 60 fps) oder bricht es ab, wird es automatisch mit Node neu geladen.
`--engine quickjs|node` bzw. `PLAYLOAD_ENGINE` erzwingt eine Engine. Node braucht
`node_host.mjs` neben dem Programm. Der Player nimmt `$PLAYLOAD_NODE`, sonst ein `node` neben
dem Programm, sonst das aus dem `PATH`.

## Starten unter Linux

```bash
git clone https://github.com/BjoernSchilberg/playload-native
cd playload-native
git submodule update --init   # Playload und QuickJS-ng (ohne dessen Testsuite)
npm install              # esbuild zum Bündeln der Engine
make                     # braucht gcc, libsdl2-dev, zlib1g-dev, xxd und node
./build/playload         # Menü mit allen Spielen aus build/games/
./build/playload build/games/snake.js
./build/playload 'https://kitao.dev/playload/app/#v1.…'   # Share-Link direkt
```

Tasten wie im Browser: Pfeile/WASD, **Z/J = Ⓐ**, **X/K = Ⓑ**, Esc = zurück/beenden,
F11 = Vollbild. Gamepads funktionieren ebenfalls (Select+Start = zurück/beenden).

### Spiele hinzufügen

`make` füllt `build/games/` mit den Playload-Beispielen und Links zu allen Spielen der
[Playload Arcade](https://kitao.dev/playload/arcade/). Eine Datei pro Spiel:

- `name.js` – Quelltext (z. B. aus dem Playload-Editor kopiert)
- `name.txt` – der Share-Link (`https://kitao.dev/playload/app/#v1.…`)

Der Menüname kommt aus `// @title …`, sonst aus dem Dateinamen.

## RGB30 (dArkOS, ArkOS & Co.)

```bash
make rgb30               # baut in einem arm64-Debian-buster-Container (podman + qemu-binfmt)
scp -r dist/ports/* ark@<rgb30>:/roms/ports/
```

Das Spiel erscheint unter **Ports → Playload**. Das Binary braucht nur `libSDL2-2.0.so.0`,
`libz` und glibc ≥ 2.17. Für die schweren Spiele enthält der Port Node.js 24 (offizieller
arm64-Build, etwa 120 MB, glibc ≥ 2.28); auf älterer Firmware bleibt es bei QuickJS.
Log: `/roms/ports/playload/log.txt`.

Gemessen auf dem RGB30 (Cortex-A55, ms pro Frame, 60 fps = 16,6 ms):

| Spiel | QuickJS | Node |
|---|---|---|
| Beispiele, Snake, Shooter … | < 1 | (nicht nötig) |
| Pac-Man | 13 | 10 |
| Shatter | 91 | 16–17 |
| Pseudo 3D Racer | 121 | 23–24 |
| Minidius | 26 | 22–23 |
| Brumaria, Cube Maze 3D, rubble. | > 2000 / > 200 | 90–150 (ruckelt) |

Steuerung auf dem Gerät: Steuerkreuz, Ⓐ/Ⓑ nach Beschriftung (über PortMasters Mapping;
bei vertauschten Tasten `PLAYLOAD_SWAP_AB=1` im Startskript), Select+Start = zurück zum Menü
bzw. beenden.

Falls Tasten nicht reagieren: `./playload --input-test` per SSH starten und Tasten drücken;
ohne SDL-Mapping lässt sich die Belegung per Umgebungsvariable setzen:
`PLAYLOAD_JOY="hoch,runter,links,rechts,A,B,select,start"` (Button-Nummern).

## Wie es funktioniert / Prüfung

- `js/build.mjs` bündelt die Engine mit Geschwindigkeits-Patches: `draw()` blittet in C,
  die Zeichenebene wird nur neu gerastert, wenn sich Bildschirm oder PCG geändert haben
  (7 ms → 0,1 ms pro Frame), `cls()` schreibt direkt, `characterKey()` wird gecacht. `put()` und
  `spr()` überspringen bei einfachem Text die Unicode-Segmentierung (`js/segments.js`; Brake & Go
  auf dem RGB30 mit Node 24: 28 → 12 ms pro Frame). Passt ein Patch nach einem Upstream-Update
  nicht mehr, bricht der Build ab.
- `js/globals.js`, `js/segmenter.js`: was QuickJS fehlt (`Intl.Segmenter`, `atob`, `console` …);
  `node tests/segmenter.test.mjs` vergleicht den Segmenter mit ICU.
- `js/node-host.js`: Node-Backend, spricht über stdin/stdout mit dem Player.
- `tests/compare.sh 600 build/games/*`: vergleicht pro Frame eine Prüfsumme mit der
  Original-Engine in Node (fester Zufalls-Seed, Eingabe-Skript).
- `tests/ay-reference.mjs` + `tests/ay_test.c`: C-Soundchip gegen den JS-Synth.
- `./build/playload --bench 300 spiel.txt`: Rechenzeit pro Frame.

Grenzen: Einige 3D-Demos (Brumaria, Cube Maze 3D, rubble., Rose in RGB light) rechnen pro
Frame so viel, dass sie auf dem RGB30 auch mit Node nur ruckelnd laufen. Kein CRT-Effekt, keine
Aufnahme-Funktion, kein Editor – dafür gibt es die Website.

## Lizenz

MIT, siehe [LICENSE](LICENSE). Playload (Takashi Kitao) und QuickJS-ng stehen unter MIT und
sind als Git-Submodule eingebunden. Die Arcade-Spiele gehören ihren Autoren; das Repo erzeugt
nur Links darauf.
