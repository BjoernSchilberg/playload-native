// Minimal Intl.Segmenter (grapheme granularity) for QuickJS, which has no Intl.
// Covers what Playload text needs: CRLF, combining marks, variation selectors,
// emoji modifiers, ZWJ sequences, tag sequences, keycaps and flag pairs.
const extend = /^[\p{M}‌︀-️\u{1f3fb}-\u{1f3ff}\u{e0020}-\u{e007f}⃣]$/u;
const regional = /^[\u{1f1e6}-\u{1f1ff}]$/u;
const pictographic = /^\p{Extended_Pictographic}$/u;

// Below U+0300 nothing extends a cluster, so most text takes the fast path.
const plain = (code) => code < 0x300;

export function graphemes(text) {
  const out = [];
  let i = 0;
  while (i < text.length) {
    const code = text.charCodeAt(i);
    if (code === 13 && text.charCodeAt(i + 1) === 10) {
      out.push({ segment: '\r\n', index: i, input: text });
      i += 2;
      continue;
    }
    if (plain(code) && (i + 1 >= text.length || plain(text.charCodeAt(i + 1)))) {
      out.push({ segment: text[i], index: i, input: text });
      i++;
      continue;
    }

    // General case, one code point at a time.
    const start = i;
    const take = () => {
      const cp = text.codePointAt(i);
      const ch = String.fromCodePoint(cp);
      i += ch.length;
      return ch;
    };
    const peek = () => (i < text.length ? String.fromCodePoint(text.codePointAt(i)) : '');
    const first = take();
    if (first !== '\n' && first !== '\r') {
      if (regional.test(first) && regional.test(peek())) take();
      while (i < text.length) {
        const next = peek();
        if (extend.test(next)) take();
        else if (next === '\u200d') {
          take();
          // A joiner links emoji only (GB11).
          if (pictographic.test(peek())) take();
        } else break;
      }
    }
    out.push({ segment: text.slice(start, i), index: start, input: text });
  }
  return out;
}

if (typeof globalThis.Intl?.Segmenter !== 'function') {
  class Segmenter {
    segment(text) {
      const input = String(text);
      return { [Symbol.iterator]: () => graphemes(input)[Symbol.iterator]() };
    }
  }
  globalThis.Intl = Object.assign(globalThis.Intl ?? {}, { Segmenter });
}
