#!/usr/bin/env node
/* Prove the Game Gear port's tests can fail.

   The same gate as snes/tools/mutate.mjs, on the third cartridge. Each mutant in the list is one
   of the engine's rules stated wrongly; it is applied to a copy of the tree and has to fail
   `make -C test gate`. A mutant that passes is a rule these tests cannot see.

   The list is the SNES port's (../../snes/tools/mutants.tsv), and that is the point: gamegear/src/game
   is snes/src/game byte for byte (test: make sync-test), so the same wrong rules are the contract
   for both ports, written down once. A mutant whose text has moved is reported as UNAPPLIED, which
   fails the gate: a list that silently stops matching the source proves nothing.

   The tree is copied, and the copy keeps the layout the test Makefile expects: the scenarios live
   in snes/fixtures, so the copy has a snes/fixtures beside the gamegear copy it is testing.

     tools/gg.sh mutation                 the whole gate
     node gamegear/tools/mutate.mjs --check     apply every mutant, build nothing
     node gamegear/tools/mutate.mjs --only=potion
     node gamegear/tools/mutate.mjs --gate=rules-test   one layer of the tests
*/
import {
  appendFileSync,
  cpSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
  readdirSync,
  statSync,
} from 'node:fs';
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { dirname, join, resolve } from 'node:path';
import { tmpdir } from 'node:os';

const gg = resolve(dirname(new URL(import.meta.url).pathname), '..');
const repo = resolve(gg, '..');
const argv = process.argv.slice(2);
const checkOnly = argv.includes('--check');
const only = argv.find((a) => a.startsWith('--only='))?.slice('--only='.length);
const report = argv.find((a) => a.startsWith('--report='))?.slice('--report='.length);
const gate =
  argv.find((a) => a.startsWith('--gate='))?.slice('--gate='.length) ??
  process.env.MUTATE_GATE ??
  'gate';
const list =
  argv.find((a) => a.startsWith('--list='))?.slice('--list='.length) ??
  join(repo, 'snes/tools/mutants.tsv');
const perMutantSeconds = Number(process.env.MUTATE_TIMEOUT ?? 240);

/** The tree the host tests build: the rules, the suites, the art, and the tools they call. */
const PARTS = ['src', 'test', 'assets', 'tools'];

/** The engine and the suites are one copy for all three ports (`common/`), so the gate's copy of the
 *  tree mirrors the shared tree beside the port's: the test Makefile names it as `../../common`, and
 *  a mutant of a rule now has to be caught by every port that compiles the one engine. */
const SHARED = join(repo, 'common');
const SHARED_PARTS = ['src', 'test', 'tools'];
const ENGINE = 'src/game/';

/** Not part of the tree's contract: a ROM build drops artifacts next to the sources. */
const GENERATED =
  /\.(gg|sms|gb|ihx|map|sym|lst|o|rel|asm|adb|lk|mem|nmf|rst|vo|vhi|vasm|vaabs|vmod|vvar|vdbg)$/;

function walk(dir, prefix = '') {
  const found = [];
  for (const entry of readdirSync(dir)) {
    const path = join(dir, entry);
    const rel = prefix ? join(prefix, entry) : entry;
    if (statSync(path).isDirectory()) {
      found.push(...walk(path, rel));
    } else if (!GENERATED.test(entry)) {
      found.push(rel);
    }
  }
  return found;
}

function digest(dir) {
  const hash = createHash('sha256');
  for (const file of walk(dir).sort()) {
    hash
      .update(file)
      .update('\0')
      .update(readFileSync(join(dir, file)));
  }
  return hash.digest('hex');
}

function isFile(path) {
  try {
    return statSync(path).isFile();
  } catch {
    return false;
  }
}

const read = (path) => readFileSync(path, 'latin1');
const out = (...line) => process.stdout.write(line.join(' ') + '\n');

const work = mkdtempSync(join(tmpdir(), 'scoundrel-gg-mutants-'));
const tree = join(work, 'gamegear');
const pristine = join(work, 'pristine');
try {
  mkdirSync(tree, { recursive: true });
  for (const part of PARTS) {
    cpSync(join(gg, part), join(tree, part), { recursive: true });
  }
  for (const part of SHARED_PARTS) {
    cpSync(join(SHARED, part), join(work, 'common', part), { recursive: true });
  }
  // The scenarios, where the test Makefile looks for them relative to the copy of gamegear/.
  mkdirSync(join(work, 'snes/fixtures'), { recursive: true });
  cpSync(join(repo, 'snes/fixtures/cases.txt'), join(work, 'snes/fixtures/cases.txt'));

  mkdirSync(pristine, { recursive: true });
  cpSync(join(gg, 'src'), join(pristine, 'src'), { recursive: true });
  cpSync(join(SHARED, 'src'), join(pristine, 'common/src'), { recursive: true });

  /** A rule lives in the shared tree; a renderer lives in the port. The list's file column is the
   *  path as the port names it, and this says where that path is in each copy of the tree. */
  const home = (file, portRoot, sharedRoot) =>
    file.startsWith(ENGINE) ? join(sharedRoot, file) : join(portRoot, file);
  const digests = () => digest(join(gg, 'src')) + digest(join(SHARED, 'src'));

  const before = digests();

  const mutants = readFileSync(list, 'latin1')
    .split('\n')
    .map((line) => line.split('\t'))
    .filter(
      (fields) => fields.length >= 4 && !fields[0].startsWith('#') && fields[0].trim() !== '',
    );

  let run = 0;
  let killed = 0;
  let survived = 0;
  let unapplied = 0;
  const survivors = [];
  const results = [];

  for (const [name, find, replace, file, sites] of mutants) {
    if (only && !name.includes(only)) {
      continue;
    }
    run++;

    const source = home(file, pristine, join(pristine, 'common'));
    if (isFile(source) === false) {
      out(`  UNAPPLIED  ${name}: ${file} is not in the tree`);
      unapplied++;
      continue;
    }
    const original = read(source);
    const needle = find.split('\\n').join('\n');
    const replacement = replace.split('\\n').join('\n');
    const expected = Number(sites ?? '1');

    const matches = original.split(needle).length - 1;
    if (matches !== expected) {
      out(
        `  UNAPPLIED  ${name}: the text matches ${matches} times in ${file}, the entry says ${expected}`,
      );
      unapplied++;
      continue;
    }

    writeFileSync(home(file, tree, join(work, 'common')), original.split(needle).join(replacement));

    if (checkOnly) {
      writeFileSync(home(file, tree, join(work, 'common')), original);
      continue;
    }

    const built = spawnSync('make', ['-C', join(tree, 'test'), gate], {
      encoding: 'latin1',
      timeout: perMutantSeconds * 1000,
      stdio: 'pipe',
    });
    if (built.status === 0) {
      out(`  SURVIVED   ${name}`);
      survivors.push(name);
      survived++;
      results.push([name, false]);
    } else {
      killed++;
      results.push([name, true]);
    }

    writeFileSync(home(file, tree, join(work, 'common')), original);
  }

  const after = digests();

  if (report) {
    const lines = results.map(
      ([name, wasKilled]) => `${gate}\t${name}\t${wasKilled ? 'killed' : 'survived'}`,
    );
    if (isFile(report)) {
      appendFileSync(report, lines.join('\n') + '\n');
    } else {
      writeFileSync(report, 'gate\tmutant\tresult\n' + lines.join('\n') + '\n');
    }
    out(`  Wrote ${lines.length} results to ${report}`);
  }

  out('');
  out(`  ${run} mutants: ${killed} killed, ${survived} survived, ${unapplied} unapplied`);
  if (checkOnly) {
    out(
      unapplied === 0
        ? '  ok: every mutant applies to exactly one place.'
        : '  FAIL: fix the entries above.',
    );
    process.exit(unapplied === 0 ? 0 : 1);
  }
  if (unapplied !== 0) {
    out('  FAIL: an unapplied mutant proves nothing. Fix the list.');
    process.exit(1);
  }
  if (before !== after) {
    out('  FAIL: the source tree changed under the run.');
    process.exit(1);
  }
  if (survived !== 0) {
    out(`  FAIL: the tests cannot see ${survived} rule(s) the engine states:`);
    for (const name of survivors) {
      out(`    ${name}`);
    }
    process.exit(1);
  }
  out('  ok: the tests see every rule on the list, and the tree is as it was.');
} finally {
  rmSync(work, { recursive: true, force: true });
}
