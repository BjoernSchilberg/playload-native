# put()-Abkürzung im Player – Implementierungsplan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `put()` und der mehrzeichige `spr()`-Weg überspringen `Intl.Segmenter` bei einfachem Text (A), und `put()` schreibt die schon geprüften Farben direkt in die Zelle (B). Beides als Build-Patches, ohne Änderung am Verhalten der Engine.

**Architecture:** Die Segment-Regel kommt als eigenes, testbares Modul nach `js/segments.js`. `js/build.mjs` fügt beim Bündeln einen Import davon in `engine.js` ein und ersetzt die beiden Segmenter-Aufrufe. B nutzt denselben Weg wie das vorhandene `CLEAR`: ein Symbol-Property an `ScrElem`, das `colors.fast(a, b)` aufruft.

**Tech Stack:** JavaScript (ES2022), esbuild, QuickJS-ng, Node 20/24, C/SDL2-Player.

**Spec:** `docs/superpowers/specs/2026-11-29-put-fast-path-design.md`

## Global Constraints

- Keine Abweichung im Bild, bei Fehlermeldungen oder Limits gegenüber der Original-Engine: `tests/compare.sh` muss dieselben Ergebnisse liefern wie vor der Änderung (alles `SAME` außer den drei bekannten Ausnahmen).
- Jeder Patch in `js/build.mjs` muss so oft passen wie erwartet, sonst schlägt der Build fehl (bestehendes Prinzip).
- `vendor/playload` wird nicht verändert (Submodul).
- In diesem Schritt kein Kontakt zu kitao/playload (kein Issue, kein PR). Upstream erst nach dem Test des Nutzers.
- Auf dem RGB30 nichts ändern ohne ausdrückliches Ja des Nutzers im Chat.
- Arbeit auf einem eigenen Branch `put-fast-path`, nicht auf `main`.

## Review Focus

- Ein einzelnes `"\r"` als Text bei `put()` oder `spr()`: muss weiter `TypeError('Character must contain one grapheme')` werfen und den Bildschirm unverändert lassen. → Test in Task 1 (Segment-Ergebnis `['\r']`) und Task 2 (compare.sh deckt keine Fehler ab, daher Fehlertest in `tests/fast-path.test.mjs`).
- Text mit `"\r\n"` und Zeichen ≥ U+0300 gemischt (`'é\r\nx'` in NFD): muss auf den Segmenter-Weg fallen. → Task 1.
- Ein einzelnes Surrogat-Halbpaar oder ein Emoji aus zwei UTF-16-Einheiten bei `put()`: nicht auf dem Schnellweg. → Task 1.
- `put()` mit `col1`/`col2` = `null`/`undefined` und mit gleichen Farben wie vorher: der Zeichenebenen-Cache (`version`) darf nicht veraltete Bilder zeigen. → compare.sh in Task 2 plus Fehler-/Cachetest in Task 2.
- `put()` außerhalb des Bildschirms (negative oder zu große Koordinaten) mit ungültigem Zeichen: Fehler kommt trotzdem, nichts wird geschrieben. → Task 2, `tests/fast-path.test.mjs`.

---

### Task 1: Segment-Regel als Modul mit Test

**Files:**
- Create: `js/segments.js`
- Create: `tests/segments.test.mjs`

**Interfaces:**
- Produces: `export function segments(segmenter, str)` in `js/segments.js`. `segmenter` ist ein Objekt mit `.segment(text)` (Intl.Segmenter oder der Ersatz aus `js/segmenter.js`), `str` ein String. Rückgabe: ein Iterable von Objekten `{ segment }`, in derselben Folge wie `segmenter.segment(str.replace(/\r\n/g, '\n'))`.

- [ ] **Step 1: Write the failing test** `tests/segments.test.mjs` (Stil wie `tests/segmenter.test.mjs`, läuft mit `node tests/segments.test.mjs`). Er vergleicht `[...segments(icu, s)].map(x => x.segment)` mit `[...icu.segment(s.replace(/\r\n/g, '\n'))].map(x => x.segment)` für:
  - feste Fälle: `''`, `'A'`, `'\r'`, `'\n'`, `'\r\n'`, `'x\r'`, `'\r\r\n'`, `'HELLO\r\nWORLD\n'`, `'˿'`, `'̀'`, `'é'`, `'àb'`, `''`, `'\ud83d'`, `'\ude00'`, `'😀'`, `'Ⓐ'`, `'ｱ'`, `'­'`, `'‍'`, alle `glyphs[].ch` einzeln (aus `vendor/playload/src/engine/glyphs.js`)
  - 5000 Zufallsstrings der Länge 0–6 aus dem Pool `['A',' ','\r','\n','˿','̀','́','‍','️','','\ud83d','\ude00','😀','👍','🏽','é','ｱ','ﾞ']` mit festem Seed.
  - Zusätzlich gegen `graphemes`-Ersatz: dieselben Vergleiche mit `{ segment: graphemes }`-Adapter aus `js/segmenter.js`.
  Ausgabe wie im Nachbartest; `process.exitCode = 1` bei Abweichung.

- [ ] **Step 2: Run test to verify it fails**
  Run: `node tests/segments.test.mjs`
  Expected: FAIL (Modul `js/segments.js` fehlt).

- [ ] **Step 3: Implement `segments(segmenter, str)`** in `js/segments.js`, Regel aus der Spec: ein einzelnes UTF-16-Zeichen außerhalb 0xD800–0xDFFF → `[{ segment: str }]`; sonst `text = str.replace(/\r\n/g, '\n')`; liegen alle Zeichen von `text` unter 0x300 → ein `{ segment }` pro Zeichen; sonst `segmenter.segment(text)`. Kurzer Kommentar mit dem Grund (unter U+0300 verbindet keine Graphem-Regel zwei Zeichen; `\r\n` ist vorher ersetzt).

- [ ] **Step 4: Run test to verify it passes**
  Run: `node tests/segments.test.mjs`
  Expected: `all … samples match` mit Exit 0.

- [ ] **Step 5: Commit**
  ```bash
  git add js/segments.js tests/segments.test.mjs
  git commit -m "Grapheme shortcut for plain text, checked against ICU"
  ```

### Task 2: Build-Patches A und B, geprüft gegen die Original-Engine

**Files:**
- Modify: `js/build.mjs` (Funktion `patch` und Plugin `enginePatches`)
- Modify: `Makefile` (Zeilen 23 und 27: `js/segments.js` als Abhängigkeit)
- Create: `tests/fast-path.test.mjs`
- Modify: `README.md`, `README.de.md` (Abschnitt „How it works“ / deutsche Entsprechung: ein Satz zur neuen Abkürzung)

**Interfaces:**
- Consumes: `segments(segmenter, str)` aus Task 1.
- Produces: `patch(source, from, to, times = 1)` in `js/build.mjs` – wirft, wenn `from` nicht genau `times`-mal vorkommt, ersetzt sonst alle Vorkommen.

- [ ] **Step 1: Write the failing test** `tests/fast-path.test.mjs`. Der Test erzeugt per `child_process.execFileSync('node', ['js/build.mjs', entry, out, 'node'])` ein Bundle aus einer kleinen Eingangsdatei im Temp-Ordner, die `createEngine` aus `vendor/playload/src/engine/engine.js` importiert, `globalThis.__pl_draw` wie in `js/node-host.js` setzt und `createEngine` als Export weiterreicht. Dasselbe Spiel-Szenario läuft gegen gebündelte und Original-Engine. Prüfungen (je `assert`):
  - `put(0, 0, '\r', 7)` wirft in beiden Engines einen `TypeError` mit gleicher Meldung; die Pixel danach sind in beiden gleich.
  - `put(-5, 99, '\r', 7)` wirft ebenso (Fehler auch außerhalb des Bildschirms).
  - `spr(0, 0, 'A\rB', 7)` wirft in beiden gleich; danach Pixel gleich.
  - Folge über 20 Frames: `cls(0)`, `put(1, 1, 'HI\nYOU', 3)`, `put(2, 2, '', null, 5)`, `put(2, 2, '', null, 5)` (gleiche Farbe erneut), `put(3, 3, 'é', undefined, undefined)`, `spr(10, 10, 'GAME OVER', 6)`, in jedem Frame `pixels` beider Engines identisch.
  - Die gebündelte Engine ruft bei `put(0, 0, 'ABC', 1)` und `put(0, 0, '', 1)` `segmenter.segment` nicht auf (Zähler über einen in die Eingangsdatei gelegten Wrapper um `Intl.Segmenter.prototype.segment`).
  Lauf: `node tests/fast-path.test.mjs`.

- [ ] **Step 2: Run test to verify it fails**
  Run: `node tests/fast-path.test.mjs`
  Expected: FAIL beim Zähler-Assert (Segmenter wird heute aufgerufen); die Gleichheits-Asserts passieren schon.

- [ ] **Step 3: Patch A in `js/build.mjs`**: `patch()` um `times` erweitern; in `engine.js` am Dateianfang `import { segments as plainSegments } from '<absoluter Pfad zu js/segments.js>';` einfügen (Pfad aus `new URL('./segments.js', import.meta.url)`); `segmenter.segment(str.replace(/\r\n/g, '\n'))` mit `times = 2` durch `plainSegments(segmenter, str)` ersetzen.

- [ ] **Step 4: Patch B in `js/build.mjs`**: neues Symbol `SETCOL` neben `CLEAR`; im bestehenden `ScrElem`-Patch zusätzlich `Object.defineProperty(this, SETCOL, { value: colors.fast })`; in `put()` `writes[i].col = pair;` durch `writes[i][SETCOL](pair[0], pair[1]);` ersetzen. `colors.fast` zählt `version` schon richtig hoch.

- [ ] **Step 5: Run tests to verify they pass**
  Run: `make && node tests/fast-path.test.mjs && node tests/segments.test.mjs && node tests/segmenter.test.mjs`
  Expected: alle Exit 0.

- [ ] **Step 6: Gegen die Original-Engine prüfen**
  Run: `tests/compare.sh 600 build/games/*` und danach `PLAYLOAD_ENGINE=node tests/compare.sh 600 build/games/*`
  Expected: dieselben drei bekannten `DIFF`-Zeilen wie vor der Änderung (vorher auf `main` laufen lassen und Ausgabe sichern), alles andere `SAME`.

- [ ] **Step 7: Messen (Desktop)**
  Run: `for g in brake-go minidius pac-man; do for e in quickjs node; do PLAYLOAD_ENGINE=$e SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/playload --bench 300 build/games/$g.txt | tail -1; done; done`
  Expected: Brake & Go mit Node deutlich unter dem Vorher-Wert (3,9 ms), keine Verschlechterung bei Pac-Man. Werte im Commit-Text festhalten.

- [ ] **Step 8: README-Sätze ergänzen** (EN und DE, beim Satz über die Engine-Patches: „`put()` skips Unicode segmentation for plain text“ bzw. deutsche Entsprechung).

- [ ] **Step 9: Commit**
  ```bash
  git add js/build.mjs Makefile tests/fast-path.test.mjs README.md README.de.md
  git commit -m "Skip the grapheme segmenter for plain text in put() and spr()"
  ```

### Task 3: RGB30-Build und Test durch den Nutzer

**Files:** keine Quelländerung; `dist/` ist ignoriert.

- [ ] **Step 1: Build für das RGB30**
  Run: `make rgb30`
  Expected: `dist/ports/playload/playload` und `node_host.mjs` neu gebaut.

- [ ] **Step 2: Nutzer fragen**, ob die neue Fassung nach `/roms/ports/playload/` auf das RGB30 darf (vorher Sicherung von `playload` und `node_host.mjs` als `*.bak-v0.1.0`). Ohne Ja hier anhalten.

- [ ] **Step 3: Kopieren und gegenmessen** (nach Ja): Dateien per `scp` kopieren, dann auf dem Gerät `cd /roms/ports/playload && for g in brake-go minidius pac-man; do PLAYLOAD_NODE=/roms/ports/playload-nodetest/v24.22.3/node PLAYLOAD_ENGINE=node SDL_VIDEODRIVER=offscreen ./playload --mute --bench 300 games/$g.txt | tail -1; done`
  Expected: Brake & Go deutlich unter 16,6 ms im Schnitt (Spike: ~10–13 ms).

- [ ] **Step 4: Nutzer testet auf dem Gerät**; Ergebnis abwarten. Branch wird erst danach gemergt oder als PR geöffnet, und das Upstream-Issue folgt als eigener Schritt nach Rückfrage.
