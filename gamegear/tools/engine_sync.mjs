#!/usr/bin/env node
/* One rules module, two cartridges.

   The Game Gear port is not a second implementation of Scoundrel: gamegear/src/game is a copy of
   snes/src/game, compiled by a different compiler for a different CPU. That is the whole reason the
   port can be trusted, and a copy is a promise that rots the moment one tree is edited. This is the
   gate that keeps it: every file of the engine, byte for byte, in both trees.

   A real difference is fixed by changing the SNES engine and re-copying, never by editing one copy.
   The ported files' header comments say so; this says it again where it can bite.
*/
import { createHash } from 'node:crypto';
import { readdirSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const root = resolve(import.meta.dirname, '../..');
const SNES = join(root, 'snes/src/game');
const GG = join(root, 'gamegear/src/game');

const digest = (bytes) => createHash('sha256').update(bytes).digest('hex').slice(0, 16);

const listed = (dir) =>
  readdirSync(dir)
    .filter((name) => name.endsWith('.c') || name.endsWith('.h'))
    .sort();

const snesFiles = listed(SNES);
const ggFiles = listed(GG);

let failures = 0;

const only = (left, right) => left.filter((name) => !right.includes(name));
for (const name of only(snesFiles, ggFiles)) {
  console.error(`  snes/src/game/${name} has no copy in gamegear/src/game`);
  failures++;
}
for (const name of only(ggFiles, snesFiles)) {
  console.error(
    `  gamegear/src/game/${name} is not in snes/src/game: the engine is copied, not forked`,
  );
  failures++;
}

for (const name of snesFiles) {
  if (!ggFiles.includes(name)) {
    continue;
  }
  const snes = readFileSync(join(SNES, name));
  const gg = readFileSync(join(GG, name));
  if (snes.equals(gg)) {
    console.log(`  ${name}: identical (${snes.length} bytes, ${digest(snes)})`);
  } else {
    console.error(`  ${name}: DIVERGED (${snes.length} vs ${gg.length} bytes, \
${digest(snes)} vs ${digest(gg)}) - copy snes/src/game/${name} over gamegear/src/game/${name}`);
    failures++;
  }
}

if (failures) {
  console.error(`engine sync: ${failures} problem(s)`);
  process.exit(1);
}
console.log(
  `engine sync: gamegear/src/game is snes/src/game, ${snesFiles.length} files, byte for byte`,
);
