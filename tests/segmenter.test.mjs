// Compares the grapheme polyfill with Node's ICU segmenter: node tests/segmenter.test.mjs
import { graphemes } from '../js/segmenter.js';
import { glyphs } from '../vendor/playload/src/engine/glyphs.js';

const samples = [
  'HELLO\r\nWORLD\n', 'Ⓐ GO  Ⓑ BACK', 'été', 'ｱｲｳ ガギグ ぱぴぷ', '👍🏽👨‍👩‍👧‍👦🇩🇪🇯🇵',
  '1️⃣#️⃣', '🏴󠁧󠁢󠁳󠁣󠁴󠁿', '❤️♥︎', 'a‍b', 'x\r', '\r\r\n', '',
  glyphs.map((g) => g.ch).join(''), glyphs.map((g) => g.ch).join('A'),
];
const icu = new Intl.Segmenter('en', { granularity: 'grapheme' });
let failures = 0;
for (const text of samples) {
  const a = graphemes(text).map((s) => s.segment), b = [...icu.segment(text)].map((s) => s.segment);
  if (JSON.stringify(a) !== JSON.stringify(b)) {
    failures++;
    const at = a.findIndex((s, i) => s !== b[i]);
    console.log('DIFF', JSON.stringify(text.slice(0, 20)), 'at', at, JSON.stringify(a[at]), JSON.stringify(b[at]));
  }
}
console.log(failures ? `${failures} failures` : `all ${samples.length} samples match ICU`);
process.exitCode = failures ? 1 : 0;
