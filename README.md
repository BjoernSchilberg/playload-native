# playload-native

A small native player for [Playload](https://github.com/kitao/playload) games – the tiny
JavaScript game engine whose games are shared as URLs – on **Linux desktops** and on
**handhelds such as the Powkiddy RGB30**, no browser needed.

It runs Playload's **own engine** (`src/engine/*.js`, only sped up while bundling, see below)
and shows it with SDL2. The AY sound chip is a one-to-one port to C.

*Deutsche Fassung: [README.de.md](README.de.md)*

## Two JavaScript engines

- **QuickJS** (built in): starts instantly and runs steadily, but has no JIT.
- **Node.js** (if installed): JIT compiled, 5–30× faster for compute-heavy games.

The default is `--engine auto`: every game starts on QuickJS. If it needs more than 14 ms per
frame (too slow for 60 fps) or fails, it is reloaded on Node automatically.
`--engine quickjs|node` or `PLAYLOAD_ENGINE` forces one engine. Node needs `node_host.mjs`
next to the program. The player takes `$PLAYLOAD_NODE`, else a `node` next to the program, else
the one in `PATH`.

## Linux

```bash
git clone https://github.com/BjoernSchilberg/playload-native
cd playload-native
git submodule update --init   # Playload and QuickJS-ng (without its test suite)
npm install              # esbuild, for bundling the engine
make                     # needs gcc, libsdl2-dev, zlib1g-dev, xxd and node
./build/playload         # menu with every game in build/games/
./build/playload build/games/snake.js
./build/playload 'https://kitao.dev/playload/app/#v1.…'   # a share link
```

Keys as in the browser: arrows/WASD, **Z/J = Ⓐ**, **X/K = Ⓑ**, Esc = back/quit,
F11 = fullscreen. Game controllers work too (Select+Start = back/quit).

### Adding games

`make` fills `build/games/` with Playload's examples and links to every game in the
[Playload Arcade](https://kitao.dev/playload/arcade/). Add one file per game:

- `name.js` – source code (e.g. copied from the Playload editor)
- `name.txt` – its share link (`https://kitao.dev/playload/app/#v1.…`)

The menu shows the `// @title …` of a game, otherwise its file name.

## RGB30 (dArkOS, ArkOS and similar)

```bash
make rgb30               # builds in an arm64 Debian buster container (podman + qemu binfmt)
scp -r dist/ports/* ark@<rgb30>:/roms/ports/
```

The game appears under **Ports → Playload**. The binary needs only `libSDL2-2.0.so.0`, `libz`
and glibc ≥ 2.17. The port also contains Node.js 24 (official arm64 build, about 120 MB,
glibc ≥ 2.28) for the heavier games; on older firmware it falls back to QuickJS.
Log: `/roms/ports/playload/log.txt`.

Measured on the RGB30 (Cortex-A55, ms per frame; 60 fps = 16.6 ms):

| Game | QuickJS | Node |
|---|---|---|
| Examples, Snake, Shooter … | < 1 | (not needed) |
| Pac-Man | 13 | 10 |
| Shatter | 91 | 16–17 |
| Pseudo 3D Racer | 121 | 23–24 |
| Minidius | 26 | 22–23 |
| Brumaria, Cube Maze 3D, rubble. | > 2000 / > 200 | 90–150 (stutters) |

Controls on the device: d-pad, Ⓐ/Ⓑ by their labels (through PortMaster's mapping; set
`PLAYLOAD_SWAP_AB=1` in the launcher if they are swapped), Select+Start = back to the menu or
quit.

If buttons do not respond: run `./playload --input-test` over SSH and press them. Pads without
an SDL mapping can be configured with
`PLAYLOAD_JOY="up,down,left,right,A,B,select,start"` (button numbers).

## How it works and how it is checked

- `js/build.mjs` bundles the engine with speed patches: `draw()` blits in C, the character
  layer is only rasterized again when the screen or PCG changed (7 ms → 0.1 ms per frame),
  `cls()` writes directly and `characterKey()` is cached. `put()` and `spr()` skip Unicode
  segmentation for plain text (`js/segments.js`; Brake & Go on the RGB30 with Node 24: 28 → 12 ms
  per frame). If a patch no longer matches after an upstream update, the build fails.
- `js/globals.js`, `js/segmenter.js`: what QuickJS lacks (`Intl.Segmenter`, `atob`, `console` …);
  `node tests/segmenter.test.mjs` compares the segmenter with ICU.
- `js/node-host.js`: the Node backend, talking to the player over stdin/stdout.
- `tests/compare.sh 600 build/games/*`: compares a checksum of every frame with the original
  engine in Node (seeded random numbers, scripted input). All games match except three whose
  behaviour depends on the clock or on how a JS engine sorts with a random comparator.
- `tests/ay-reference.mjs` + `tests/ay_test.c`: the C sound chip against the JS synthesizer.
- `./build/playload --bench 300 game.txt`: computing time per frame.

Limits: some 3D demos (Brumaria, Cube Maze 3D, rubble., Rose in RGB light) compute so much per
frame that they stutter on the RGB30 even with Node. No CRT effect, no recording, no editor –
use the [Playload website](https://kitao.dev/playload/) for those.

## License

MIT, see [LICENSE](LICENSE). Playload (by Takashi Kitao) and QuickJS-ng are MIT licensed and
included as git submodules. Arcade games belong to their authors; this repository only
generates links to them.
