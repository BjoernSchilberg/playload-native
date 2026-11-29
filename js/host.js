// Native host for Playload: runs the original engine inside QuickJS.
// The C side calls playload.load(), playload.frame(mask) and reads playload.out / playload.snd.
import './globals.js';
import './segmenter.js';
import { createEngine } from '../vendor/playload/src/engine/engine.js';
import { compileScore } from '../vendor/playload/src/engine/sound.js';
import { glyphs } from '../vendor/playload/src/engine/glyphs.js';

const presets = glyphs.map(({ ch, rows, ink, paper }) => ({ ch, rows, ink, paper }));
const OPS = { note: 1, repeat: 2, T: 3, M: 4, V: 5, W: 6, X: 7, U: 8, H: 9 };

// Flatten sound commands: [count, then per sound: ch, events, fixedVolume, events * (op, a, b)].
function packSounds(list) {
  if (!list.length) return null;
  let size = 1;
  for (const { score } of list) size += 3 + score.code.length * 3;
  const out = new Float64Array(size);
  let i = 0;
  out[i++] = list.length;
  for (const { ch, score } of list) {
    out[i++] = ch;
    out[i++] = score.code.length;
    out[i++] = score.fixedVolume ? 1 : 0;
    for (const event of score.code) {
      out[i++] = OPS[event.op];
      if (event.op === 'note') {
        out[i++] = event.frequency;
        out[i++] = event.beats;
      } else if (event.op === 'repeat') {
        out[i++] = event.start;
        out[i++] = event.count;
      } else {
        out[i++] = event.value ?? 0;
        out[i++] = 0;
      }
    }
  }
  return out;
}

function gameLine(error) {
  const match = /playload-game\.js:(\d+)/.exec(error?.stack ?? '');
  return match ? Math.max(1, Number(match[1]) - 2) : 0;
}

let engine = null,
  tick = null,
  mode = 'none',
  menu = null;

function present(delay = 0) {
  playload.out = engine.pixels;
  playload.snd = packSounds(engine.sounds());
  return delay;
}

function wrap(text, width) {
  const lines = [];
  for (const paragraph of String(text).split('\n')) {
    let line = '';
    for (const word of paragraph.split(' ')) {
      let rest = word;
      while (rest.length > width) {
        if (line) lines.push(line);
        lines.push(rest.slice(0, width));
        rest = rest.slice(width);
        line = '';
      }
      if (!rest) continue;
      if ((line + ' ' + rest).trim().length > width) {
        lines.push(line);
        line = rest;
      } else line = (line ? line + ' ' : '') + rest;
    }
    lines.push(line);
  }
  return lines;
}

// Replace characters the font cannot show (errors may contain anything).
const ascii = (text) => String(text).replace(/[^\x20-\x7e\n]/g, '?');

const playload = {
  out: null,
  snd: null,
  chosen: -1,
  error: '',

  // Tests: a seeded Math.random, so runs can be compared with the browser engine.
  seed(value) {
    let state = value >>> 0;
    Math.random = () => {
      state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
      return state / 4294967296;
    };
  },

  load(source) {
    mode = 'game';
    engine = createEngine(presets, compileScore);
    const api = engine.api;
    tick = new Function(
      ...Object.keys(api),
      source +
        '\n;return typeof tick === "function" ? tick : null;\n//# sourceURL=playload-game.js',
    )(...Object.values(api));
    if (!tick) throw new Error('Define function tick()');
    return present(engine.step(tick));
  },

  frame(mask) {
    if (mode === 'menu') return menu.frame(mask);
    if (mode !== 'game') return 0;
    engine.input(mask);
    return present(engine.step(tick));
  },

  // A full-screen message, used for errors.
  message(title, text) {
    mode = 'message';
    engine = createEngine(presets, () => {});
    const { put, cls } = engine.api;
    cls(0);
    put(1, 1, ascii(title).slice(0, 18), 3);
    wrap(ascii(text), 18)
      .slice(0, 13)
      .forEach((line, row) => put(1, 3 + row, line, 7));
    put(1, 17, 'B/START: BACK', 2);
    return present();
  },

  errorText(error) {
    const line = gameLine(error);
    return (line ? 'Line ' + line + ': ' : '') + String(error?.message ?? error);
  },

  menu(names, title) {
    mode = 'menu';
    playload.chosen = -1;
    engine = createEngine(presets, compileScore);
    menu = createMenu(engine, names, title);
    return menu.frame(0);
  },
};

function createMenu(menuEngine, names, title) {
  const { put, cls, spr, btnp, play } = menuEngine.api;
  const rows = 14;
  let cursor = 0,
    top = 0;

  function draw() {
    cls(0);
    put(1, 0, ascii(title).slice(0, 18), 6);
    if (!names.length) {
      put(1, 3, 'No games found.', 7);
      put(1, 5, 'Put .js or .txt', 2);
      put(1, 6, 'files into games/', 2);
    }
    for (let i = 0; i < rows && top + i < names.length; i++) {
      // Titles may use kana and emoji; the font shows those, unknown ones stay blank.
      const name = [...new Intl.Segmenter().segment(names[top + i].replace(/[\r\n]/g, ' '))]
        .slice(0, 17)
        .map((part) => part.segment)
        .join('');
      put(2, 2 + i, name, top + i === cursor ? 7 : 2);
    }
    if (top > 0) put(19, 2, '⬆', 2);
    if (top + rows < names.length) put(19, 15, '⬇', 2);
    put(1, 17, 'A:PLAY SEL+ST:QUIT', 2);
  }

  draw();
  return {
    frame(mask) {
      menuEngine.input(mask);
      return present(
        menuEngine.step(() => {
          if (!names.length) return;
          const before = cursor;
          if (btnp(0)) cursor = (cursor + names.length - 1) % names.length;
          if (btnp(1)) cursor = (cursor + 1) % names.length;
          if (btnp(2)) cursor = Math.max(0, cursor - rows);
          if (btnp(3)) cursor = Math.min(names.length - 1, cursor + rows);
          if (cursor < top) top = cursor;
          if (cursor >= top + rows) top = cursor - rows + 1;
          if (before !== cursor) {
            draw();
            play(0, 'T240O6N1c');
          }
          if (btnp(4)) playload.chosen = cursor;
          spr(8, (2 + cursor - top) * 8, '▶', 6);
        }),
      );
    },
  };
}

// One entry point for both backends (QuickJS in-process, Node over a pipe).
playload.request = (kind, number, a, b) => {
  switch (kind) {
    case 'f':
      return playload.frame(number);
    case 'l':
      return playload.load(a);
    case 'm':
      return playload.menu(JSON.parse(a), b);
    case 'e':
      return playload.message(a, b);
    case 's':
      playload.seed(number);
      return 0;
  }
  throw new Error('Unknown request ' + kind);
};

globalThis.playload = playload;
