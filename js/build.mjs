// Bundle the Playload engine for QuickJS with two speed patches to engine.js:
// 1. draw() blits with a native function (the pixel loop is slow in an interpreter).
// 2. render() reuses the character-screen layer while no screen cell or PCG data changed.
// Each patch must match exactly once, so a changed upstream engine fails the build loudly.
import { build } from 'esbuild';
import { argv } from 'node:process';

const [entry, outfile, platform = 'neutral'] = argv.slice(2);

function patch(source, from, to) {
  const count = source.split(from).length - 1;
  if (count !== 1) throw new Error(`engine.js patch matched ${count} times: ${from.slice(0, 60)}`);
  return source.replace(from, to);
}

const enginePatches = {
  name: 'engine-patches',
  setup(b) {
    b.onLoad({ filter: /engine[\\/]engine\.js$/ }, async ({ path }) => {
      const { readFile } = await import('node:fs/promises');
      let s = await readFile(path, 'utf8');

      s = patch(
        s,
        'const random = Math.random;',
        "const random = Math.random;\n  const nativeDraw = globalThis.__pl_draw;\n  const keyCache = new Map(),\n    CLEAR = Symbol('clear');\n  let version = 0;",
      );
      // Screen characters and colors: count only real changes.
      s = patch(
        s,
        'chr = characterKey(value);',
        'const next = characterKey(value);\n            if (next !== chr) version++;\n            chr = next;',
      );
      s = patch(
        s,
        'else target[index] = next[index];',
        'else {\n          if (target[index] !== next[index]) version++;\n          target[index] = next[index];\n        }',
      );
      s = patch(
        s,
        'values[0] = next[0];\n          values[1] = next[1];',
        'if (values[0] !== next[0] || values[1] !== next[1]) version++;\n          values[0] = next[0];\n          values[1] = next[1];',
      );
      // characterKey() is pure: cache its non-ASCII results (normalize + segment is slow).
      s = patch(
        s,
        "    const normalized = chr.normalize('NFC')",
        "    const known = keyCache.get(chr);\n    if (known !== undefined) return known;\n    const normalized = chr.normalize('NFC')",
      );
      s = patch(
        s,
        'return normalized;',
        'if (keyCache.size >= 4096) keyCache.clear();\n    keyCache.set(chr, normalized);\n    return normalized;',
      );
      // cls(): clear each cell directly instead of through its validating setters.
      s = patch(
        s,
        '    return {\n      enumerable: true,\n      get: () => pair,',
        '    return {\n      fast(a, b) {\n        if (values[0] !== a || values[1] !== b) version++;\n        values[0] = a;\n        values[1] = b;\n      },\n      enumerable: true,\n      get: () => pair,',
      );
      s = patch(
        s,
        "let chr = ' ';",
        "let chr = ' ';\n      const colors = colorPair([null, null], true);\n      Object.defineProperty(this, CLEAR, {\n        value: (col) => {\n          if (chr !== ' ') version++;\n          chr = ' ';\n          colors.fast(null, col);\n        },\n      });",
      );
      s = patch(s, 'col: colorPair([null, null], true),', 'col: colors,');
      s = patch(
        s,
        "      for (const element of row) {\n        element.chr = ' ';\n        element.col = [null, col];\n      }",
        '      for (const element of row) element[CLEAR](col);',
      );
      // Every pattern or PCG color write goes through writePcg().
      s = patch(
        s,
        'function writePcg(owner, target, next, start = 0, end = next.length) {',
        'function writePcg(owner, target, next, start = 0, end = next.length) {\n    version++;',
      );
      s = patch(
        s,
        /function draw\(chr, x, y, col1, col2\) \{[\s\S]*?\n  \}\n\n  function render\(\) \{\n/.exec(s)[0],
        `function draw(chr, x, y, col1, col2) {
    nativeDraw(pixels, patterns.get(lookup(chr)), x, y, col1, col2 === null ? -1 : col2);
  }

  const base = new Uint8Array(width * height);
  let baseVersion = -1;
  function render() {
    if (baseVersion === version) pixels.set(base);
    else {
`,
      );
      s = patch(
        s,
        '          element.col[1] ?? standard[1],\n        );\n      }\n',
        '          element.col[1] ?? standard[1],\n        );\n      }\n      base.set(pixels);\n      baseVersion = version;\n    }\n',
      );
      return { contents: s, loader: 'js' };
    });
  },
};

await build({
  entryPoints: [entry],
  outfile,
  bundle: true,
  format: platform === 'node' ? 'esm' : 'iife',
  platform,
  target: 'es2022',
  minifyWhitespace: true,
  plugins: [enginePatches],
  logLevel: 'warning',
});
