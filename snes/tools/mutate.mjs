#!/usr/bin/env node
/*
 * Prove the tests can fail.
 *
 * Each mutant in tools/mutants.tsv is one of the engine's rules, stated wrongly. This applies them
 * one at a time to a copy of the tree and runs each through the same `make -C test test` gate the
 * rules are tested by: a mutant that passes that gate is a rule the tests cannot see, so the list is
 * the contract the tests are trusted to keep.
 *
 * Stryker has no 65816 mutant generator, so the C port gets no mutation gate for free, and this is
 * the substitute.
 *
 * Mutants are applied to a copy. A mutant applied to src/ is a mutated specification, so the source
 * tree has to come out of this byte for byte as it went in, and the run says so at the end.
 *
 *   tools/mutate.sh              the whole gate
 *   tools/mutate.sh --check      apply every mutant, build nothing: the fast way to find an entry
 *                                whose source text has moved
 *   tools/mutate.sh --only=potion   only the mutants whose name matches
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
import { dirname, join, relative, resolve } from 'node:path';
import { tmpdir } from 'node:os';

const snes = resolve(dirname(new URL(import.meta.url).pathname), '..');
const repo = resolve(snes, '..');
const argv = process.argv.slice(2);
const checkOnly = argv.includes('--check');
const only = argv.find((a) => a.startsWith('--only='))?.slice('--only='.length);
const report = argv.find((a) => a.startsWith('--report='))?.slice('--report='.length);
// The gate a mutant has to fail. The default is every suite; one suite at a time is how the gate
// says which layer of the tests is the one that sees a rule.
const gate =
  argv.find((a) => a.startsWith('--gate='))?.slice('--gate='.length) ??
  process.env.MUTATE_GATE ??
  'test';
const perMutantSeconds = Number(process.env.MUTATE_TIMEOUT ?? 180);

/** The tree the host tests build: the rules, the suites, the scenarios, and the art headers. */
const PARTS = ['src', 'test', 'fixtures', 'assets'];

/** The engine and the rules suite are one copy for all three ports (`common/`), so the gate's copy of
 *  the tree mirrors the shared tree beside the port's: the test Makefile names it as `../../common`,
 *  and a mutant of a rule now has to be caught by every port that compiles the one engine. */
const SHARED = join(repo, 'common');
const SHARED_PARTS = ['src', 'test', 'tools'];
const ENGINE = 'src/game/';

/** Every file under a directory, as paths relative to it. The SNES build drops generated .asm and .o
 *  files next to the sources, so a ROM build running alongside this gate must not count as the tree
 *  changing - the guard is about the rules, and it has to say so truthfully. */
const GENERATED = /\.(asm|o|ps|obj|smd|map|sym|symfull|sfc)$/;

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

/** True when the path is a file. */
function isFile(path) {
  try {
    return statSync(path).isFile();
  } catch {
    return false;
  }
}

const read = (path) => readFileSync(path, 'latin1');

const out = (...line) => process.stdout.write(line.join(' ') + '\n');

const work = mkdtempSync(join(tmpdir(), 'scoundrel-mutants-'));
const tree = join(work, 'snes');
const pristine = join(work, 'pristine');
try {
  mkdirSync(tree, { recursive: true });
  for (const part of PARTS) {
    cpSync(join(snes, part), join(tree, part), { recursive: true });
  }
  for (const part of SHARED_PARTS) {
    cpSync(join(SHARED, part), join(work, 'common', part), { recursive: true });
  }
  // Pristine copies under the same path the list uses (src/...), so each mutant starts from the rules
  // as they are and no mutant is applied on top of the one before it.
  mkdirSync(pristine, { recursive: true });
  cpSync(join(snes, 'src'), join(pristine, 'src'), { recursive: true });
  cpSync(join(SHARED, 'src'), join(pristine, 'common/src'), { recursive: true });

  /** A rule lives in the shared tree; a renderer lives in the port. The list's file column is the path
   *  as the port names it, and this says where that path is in each copy of the tree. */
  const home = (file, portRoot, sharedRoot) =>
    file.startsWith(ENGINE) ? join(sharedRoot, file) : join(portRoot, file);
  const digests = () => digest(join(snes, 'src')) + digest(join(SHARED, 'src'));

  const before = digests();

  const mutants = readFileSync(join(snes, 'tools/mutants.tsv'), 'latin1')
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

    // One rule, and the sites the rule is written at: a text that matches more times than the entry
    // says is a mutant that changes rules the entry does not name, and one that matches fewer has not
    // moved with the source.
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
    // One line per mutant, naming the gate this run asked: several runs into one file say which layer
    // of the tests sees which rule.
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
