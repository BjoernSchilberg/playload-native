// Runs a game in Node with the original, unpatched Playload engine and writes the
// same per-frame hashes as `playload --bench N --dump FILE`, for exact comparison.
import { readFileSync, writeFileSync } from 'node:fs';
import { inflateRawSync } from 'node:zlib';
import { createEngine } from '../vendor/playload/src/engine/engine.js';
import { compileScore } from '../vendor/playload/src/engine/sound.js';
import { glyphs } from '../vendor/playload/src/engine/glyphs.js';

const [file, frameCount, out] = process.argv.slice(2);
let text = readFileSync(file, 'utf8');
const link = /#v?1\.([A-Za-z0-9_-]+)/.exec(text.trim());
if (link && /^\s*(http|#|kitao)/.test(text)) text = inflateRawSync(Buffer.from(link[1], 'base64url')).toString();

let state = 12345;
Math.random = () => {
  state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
  return state / 4294967296;
};

const presets = glyphs.map(({ ch, rows, ink, paper }) => ({ ch, rows, ink, paper }));
const engine = createEngine(presets, compileScore);
const api = engine.api;
const tick = new Function(...Object.keys(api), text + '\n;return typeof tick === "function" ? tick : null;')(
  ...Object.values(api),
);
engine.step(tick);
engine.sounds();

const chunks = [];
for (let frames = 0; frames < Number(frameCount); frames++) {
  const mask =
    ((Math.trunc((frames * 7) / 13) % 5 === 0 ? 16 : 0) | (1 << (Math.trunc(frames / 23) % 4)) |
      (Math.trunc(frames / 31) % 3 === 0 ? 32 : 0));
  engine.input(mask);
  const result = engine.step(tick);
  engine.sounds();
  const pixels = engine.pixels;
  let hash = 2166136261;
  for (let i = 0; i < pixels.length; i++) hash = Math.imul(hash ^ pixels[i], 16777619) >>> 0;
  chunks.push(`${frames} ${hash.toString(16).padStart(8, '0')} ${result}\n`);
}
writeFileSync(out, chunks.join(''));
