// The patched engine (js/build.mjs) against the original one for put()/spr() text: same pixels and
// errors, and no grapheme segmenter for plain text. Run: node tests/fast-path.test.mjs
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createEngine as original } from '../vendor/playload/src/engine/engine.js';
import { glyphs } from '../vendor/playload/src/engine/glyphs.js';

const root = fileURLToPath(new URL('..', import.meta.url));
const dir = mkdtempSync(join(tmpdir(), 'playload-fast-path-'));
writeFileSync(
  join(dir, 'entry.mjs'),
  `export { createEngine } from ${JSON.stringify(join(root, 'vendor/playload/src/engine/engine.js'))};
export const calls = { segment: 0 };
const segment = Intl.Segmenter.prototype.segment;
Intl.Segmenter.prototype.segment = function (text) { calls.segment++; return segment.call(this, text); };
// The JS blit of js/node-host.js.
globalThis.__pl_draw = (pixels, pattern, x, y, col1, col2) => {
  for (let row = 0; row < 8; row++) {
    const py = y + row;
    if (py < 0 || py >= 144) continue;
    for (let bit = 0; bit < 8; bit++) {
      const px = x + bit;
      if (px < 0 || px >= 160) continue;
      if (pattern[row] & (128 >> bit)) pixels[py * 160 + px] = col1;
      else if (col2 >= 0) pixels[py * 160 + px] = col2;
    }
  }
};
`,
);
execFileSync('node', [join(root, 'js/build.mjs'), join(dir, 'entry.mjs'), join(dir, 'bundle.mjs'), 'node']);
const { createEngine: patched, calls } = await import(join(dir, 'bundle.mjs'));
rmSync(dir, { recursive: true });

const presets = glyphs.map(({ ch, rows, ink, paper }) => ({ ch, rows, ink, paper }));
const engines = [original(presets), patched(presets)];
const pixels = () => engines.map((e) => Array.from(e.pixels));
const error = (f) => {
  try {
    f();
  } catch (e) {
    return `${e.name}: ${e.message}`;
  }
  return 'no error';
};

// Invalid text throws the same error, also off screen, and leaves the screen as it was.
for (const call of [
  (api) => api.put(0, 0, '\r', 7),
  (api) => api.put(-5, 99, '\r', 7),
  (api) => api.put(0, 0, '\r\r\n', 7),
  (api) => api.spr(0, 0, 'A\rB', 7),
]) {
  engines.forEach((e) => e.step(() => e.api.put(0, 0, 'OK', 5)));
  const [a, b] = engines.map((e) => error(() => call(e.api)));
  assert.match(a, /TypeError/);
  assert.equal(b, a);
  const [pa, pb] = pixels();
  assert.deepEqual(pb, pa);
}

// A scripted run: every frame has the same pixels.
for (let frame = 0; frame < 20; frame++) {
  const [pa, pb] = engines.map((e) => {
    e.step(() => {
      const { cls, put, spr } = e.api;
      if (frame % 5 === 0) cls(frame % 8);
      put(1, 1, 'HI\nYOU', 3);
      put(2, 2, '', null, 5);
      put(2, 2, '', null, frame % 2 ? 5 : 6);
      put(3, 3, 'é', undefined, undefined);
      put(frame, 4, 'é ok', frame % 8);
      spr(10, 10 + frame, 'GAME OVER', 6);
    });
    return Array.from(e.pixels);
  });
  assert.deepEqual(pb, pa, `frame ${frame}`);
}

// Plain text never reaches the segmenter.
calls.segment = 0;
engines[1].step(() => {
  engines[1].api.put(0, 0, 'ABC', 1);
  engines[1].api.put(0, 1, '', 1);
  engines[1].api.spr(0, 0, 'GAME OVER', 1);
});
assert.equal(calls.segment, 0, 'segmenter calls for plain text');
console.log('fast path: same pixels and errors as the original engine');
