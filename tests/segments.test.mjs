// Checks the plain-text shortcut of put()/spr() against full segmentation: node tests/segments.test.mjs
// segments(segmenter, str) must yield what segmenter.segment(str.replace(/\r\n/g, '\n')) yields.
import { segments } from '../js/segments.js';
import { graphemes } from '../js/segmenter.js';
import { glyphs } from '../vendor/playload/src/engine/glyphs.js';

const fixed = [
  '', 'A', '\r', '\n', '\r\n', 'x\r', '\r\r\n', 'HELLO\r\nWORLD\n', '˿', '̀', 'é',
  'àb', 'é\r\nx', '', '\ud83d', '\ude00', '😀', 'Ⓐ', 'ｱ', '­', '‍',
  ...glyphs.map((g) => g.ch),
];
const pool = ['A', ' ', '\r', '\n', '˿', '̀', '́', '‍', '️', '',
  '\ud83d', '\ude00', '😀', '👍', '🏽', 'é', 'ｱ', 'ﾞ'];
let seed = 12345;
const next = (n) => ((seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) % n);
const random = Array.from({ length: 5000 }, () =>
  Array.from({ length: next(7) }, () => pool[next(pool.length)]).join(''),
);

const segmenters = {
  icu: new Intl.Segmenter('en', { granularity: 'grapheme' }),
  polyfill: { segment: graphemes },
};
let failures = 0;
for (const [name, segmenter] of Object.entries(segmenters)) {
  for (const text of [...fixed, ...random]) {
    const a = [...segments(segmenter, text)].map((s) => s.segment);
    const b = [...segmenter.segment(text.replace(/\r\n/g, '\n'))].map((s) => s.segment);
    if (JSON.stringify(a) !== JSON.stringify(b)) {
      if (++failures <= 10) console.log('DIFF', name, JSON.stringify(text), JSON.stringify(a), JSON.stringify(b));
    }
  }
}
const total = 2 * (fixed.length + random.length);
console.log(failures ? `${failures} failures` : `all ${total} samples match`);
process.exitCode = failures ? 1 : 0;
