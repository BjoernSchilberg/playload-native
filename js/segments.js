// Grapheme segments of put()/spr() text, the same as segmenter.segment(str.replace(/\r\n/g, '\n')),
// but without the segmenter for plain text: Intl.Segmenter is slow even with a JIT, and games
// write hundreds of characters per frame. One UTF-16 unit that is not a surrogate is always one
// grapheme, and below U+0300 only CR LF is joined (it can remain: '\r\r\n' becomes '\r\n').
export function segments(segmenter, str) {
  if (str.length === 1) {
    const code = str.charCodeAt(0);
    if (code < 0xd800 || code > 0xdfff) return [{ segment: str }];
  }
  const text = str.replace(/\r\n/g, '\n');
  for (let i = 0; i < text.length; i++) {
    const code = text.charCodeAt(i);
    if (code >= 0x300 || (code === 13 && text.charCodeAt(i + 1) === 10))
      return segmenter.segment(text);
  }
  return Array.from(text, (segment) => ({ segment }));
}
