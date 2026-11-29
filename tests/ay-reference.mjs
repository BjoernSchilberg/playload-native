// Renders scores with the original JS AY synth and writes them in the packed form
// used by the native player, plus the expected samples: ay-reference.mjs OUT_DIR
import { writeFileSync } from 'node:fs';
import { AY, compileScore } from '../vendor/playload/src/engine/sound.js';

const OPS = { note: 1, repeat: 2, T: 3, M: 4, V: 5, W: 6, X: 7, U: 8, H: 9 };
const scores = [
  'T240V12O6N1cG',
  'T120O4 3cdefgab C',
  'W3X200U O3 5c&g',
  'M56V15 O2 1(cC)',
  'T200 V10 O5 ((3c#d$e)3 f)2 _5g 10abc',
  'M15 W7 X1000 U O4 9c H 1d',
];
const out = process.argv[2];
const samples = 48000;
scores.forEach((source, n) => {
  const score = compileScore(source);
  const ay = new AY(48000);
  ay.play(n % 3, score);
  if (n === 4) ay.play(1, compileScore('V8O3 2(gG)4')), ay.play(2, compileScore('M42 V9 O1 6c'));
  writeFileSync(`${out}/${n}.f64`, Buffer.from(ay.render(samples).map((v) => v).buffer));
  const packed = [];
  const pack = (ch, s) => {
    packed.push(ch, s.code.length, s.fixedVolume ? 1 : 0);
    for (const e of s.code)
      packed.push(OPS[e.op], e.op === 'note' ? e.frequency : e.op === 'repeat' ? e.start : (e.value ?? 0),
        e.op === 'note' ? e.beats : e.op === 'repeat' ? e.count : 0);
  };
  pack(n % 3, score);
  if (n === 4) pack(1, compileScore('V8O3 2(gG)4')), pack(2, compileScore('M42 V9 O1 6c'));
  writeFileSync(`${out}/${n}.score`, Buffer.from(new Float64Array(packed).buffer));
});
