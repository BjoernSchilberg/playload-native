// Fills a games folder from the Playload checkout: the bundled examples (MIT) and
// links to the games of the Playload Arcade (data/arcade.json): games.mjs PLAYLOAD OUT
import { copyFileSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const [playload, out] = process.argv.slice(2);
mkdirSync(out, { recursive: true });

const examples = readdirSync(join(playload, 'examples')).filter((name) => name.endsWith('.js'));
for (const name of examples) copyFileSync(join(playload, 'examples', name), join(out, name));

const slug = (text) =>
  text
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-|-$/g, '');
const arcade = JSON.parse(readFileSync(join(playload, 'data', 'arcade.json'), 'utf8'));
const used = new Set(examples.map((name) => name.replace(/\.js$/, '')));
for (const game of arcade) {
  let name = slug(game.title) || 'game';
  if (used.has(name)) name += '-' + (slug(game.author) || 'arcade');
  for (let n = 2; used.has(name); n++) name = name.replace(/-\d+$/, '') + '-' + n;
  used.add(name);
  writeFileSync(join(out, name + '.txt'), 'https://kitao.dev' + game.url + '\n');
}
console.log(`${examples.length} examples, ${arcade.length} arcade links -> ${out}`);
