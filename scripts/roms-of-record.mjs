#!/usr/bin/env node
// Build the ROMs of record the emulator carts are made from.
//
// No cartridge is committed here, and no compiler is installed: each port's build is a
// **manifest its own tool prints** (`gb/tools/gb_rom.mjs --json`,
// `gamegear/tools/gg_rom.mjs --json`), and romdev's bundled WASM SDCC runs that manifest
// (`build({output:'rom'})`). The manifest also names the post-build step that turns the
// linked binary into a cartridge — the Nintendo logo and title for the Game Boy, the
// `TMR SEGA` window for the Game Gear — so this script runs it and then the step's own
// `--check`, which is the gate that says the header landed.
//
//   node scripts/roms-of-record.mjs              # every handheld port
//   node scripts/roms-of-record.mjs --port=gb    # one port
//   node scripts/roms-of-record.mjs --report     # print romdev's whole build reply
//
// This is CI's step before `npm run emulators:build`: a site deploy has to make the ROM
// from source, because the tree carries no ROM. What the SNES port needs is 816-tcc, the
// 65816 compiler inside PVSnesLib, which romdev does not have (`platform({op:'toolchains'})`
// lists `asar`, an assembler) — so that ROM comes from `./snes/tools/snes.sh rom`, the
// port's own container, in the workflow, and is not a target here.
//
// A ROM already on disk that matches its pin in `web/emulators/manifest.json` is left
// alone: the pin is the claim, and a matching file needs no rebuild. A ROM that does not
// match is reported as drift and fails, which is the same claim
// `scripts/emulator-carts.mjs --check` makes about carts.
import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { existsSync, readFileSync, unlinkSync } from 'node:fs';
import { join } from 'node:path';
import { McpOverHttp } from './mcp-over-http.mjs';

const ROOT = join(import.meta.dirname, '..');
const SERVER = join(ROOT, 'node_modules', '.bin', 'romdevtools');
const PORT = Number(process.env.SCOUNDREL_ROMDEV_PORT ?? 7359);
const SESSION = 'scoundrel-roms-of-record';

/** The ports whose build is a manifest romdev can run. `recipe` prints it; `rom` is where
 * it lands and what `build-emulators.mjs` recompiles. */
const TARGETS = [
  { port: 'gb', rom: 'gb/scoundrel.gb', recipe: 'gb/tools/gb_rom.mjs' },
  { port: 'gamegear', rom: 'gamegear/scoundrel.gg', recipe: 'gamegear/tools/gg_rom.mjs' },
];

const flags = process.argv.slice(2);
const wanted = flags
  .filter((flag) => flag.startsWith('--port='))
  .map((flag) => flag.slice('--port='.length));
const reportAll = flags.includes('--report');

const sha256 = (bytes) => createHash('sha256').update(bytes).digest('hex');
const short = (hash) => `${hash.slice(0, 8)}…`;

const pins = new Map(
  JSON.parse(readFileSync(join(ROOT, 'web/emulators/manifest.json'), 'utf8'))
    .carts.map((entry) => [entry.port, entry])
    .filter(([port]) => port !== undefined),
);

/** `node <recipe> --json`, parsed. The recipe is the port's own file, so this script
 * knows no source names, flags or addresses: the manifest is the single source.
 *
 * The precondition is the paths the build will actually read — `sourcesPaths`,
 * `includePaths`, `crt0Path` — every one of which has to exist. The manifest's own
 * `missing` list is printed, not enforced: it joins every source to the port's directory
 * (`gg_rom.mjs:292-296`), so it names `gamegear/src/game/cards.c` for an engine that lives
 * in `common/src/game`, and a checkout that builds fine reports those paths missing.
 * Measured on this tree: 9 "missing" paths, all of them the shared engine, and the build
 * runs from the same manifest. */
const readRecipe = (target) => {
  const run = spawnSync(process.execPath, [join(ROOT, target.recipe), '--json'], {
    cwd: ROOT,
    encoding: 'utf8',
  });
  if (run.status !== 0) {
    throw new Error(`${target.recipe} --json: ${run.stderr.trim() || `exit ${run.status}`}`);
  }
  const recipe = JSON.parse(run.stdout);
  if (recipe.build === undefined) {
    throw new Error(`${target.recipe} printed no build manifest (keys: ${Object.keys(recipe)})`);
  }
  const reads = [
    ...Object.values(recipe.build.sourcesPaths ?? {}),
    ...Object.values(recipe.build.includePaths ?? {}),
    recipe.build.crt0Path,
  ].filter((path) => typeof path === 'string' && !existsSync(path));
  if (reads.length > 0) {
    throw new Error(
      `${target.recipe}: the build would read files that are not here: ${reads.join(', ')}`,
    );
  }
  if (Array.isArray(recipe.missing) && recipe.missing.length > 0) {
    console.log(
      `${target.port}: the manifest calls ${recipe.missing.length} paths missing ` +
        `(${recipe.missing.map((path) => path.slice(ROOT.length + 1)).join(', ')}); ` +
        'the build reads none of them',
    );
  }
  return recipe;
};

/** One shell command from the manifest, with the repository as its cwd. */
const runStep = (command, label) => {
  const run = spawnSync('sh', ['-c', command], { cwd: ROOT, stdio: 'inherit' });
  if (run.status !== 0) {
    throw new Error(`${label} failed: \`${command}\` exited ${run.status}`);
  }
};

const builtPath = (result) => {
  const report = result.structuredContent ?? JSON.parse(result.content[0].text);
  if (report.error !== undefined) {
    throw new Error(report.error);
  }
  const path = report.path ?? report.romPath ?? report.outputPath;
  if (typeof path !== 'string' || !existsSync(path)) {
    throw new Error(`build reported no ROM path (keys: ${Object.keys(report).join(', ')})`);
  }
  return { path, report };
};

const runnable = [];
for (const target of TARGETS) {
  if (wanted.length > 0 && !wanted.includes(target.port)) {
    continue;
  }
  const pin = pins.get(target.port);
  const rom = join(ROOT, target.rom);
  if (existsSync(rom) && pin?.romSha256 !== undefined) {
    const bytes = readFileSync(rom);
    if (sha256(bytes) === pin.romSha256 && bytes.length === pin.romBytes) {
      console.log(
        `${target.port}: ${target.rom} is already the ROM of record ` +
          `(${bytes.length} B, ${short(pin.romSha256)})`,
      );
      continue;
    }
    console.error(
      `${target.port}: ${target.rom} is ${bytes.length} B, sha256 ${short(sha256(bytes))}, ` +
        `and the pin says ${pin.romBytes} B, ${short(pin.romSha256)}: rebuilding`,
    );
  }
  runnable.push(target);
}

if (runnable.length === 0) {
  console.log('nothing to build: every ROM of record is on disk and matches its pin');
  process.exit(0);
}

const client = new McpOverHttp({ server: SERVER, port: PORT, session: SESSION, client: SESSION });
await client.start();
let failed = 0;
for (const target of runnable) {
  const started = Date.now();
  try {
    const recipe = readRecipe(target);
    const result = await client.call('build', recipe.build);
    if (reportAll) {
      console.log(
        `${target.port}: build report: ${JSON.stringify(result.structuredContent ?? result.content)}`,
      );
    }
    const built = builtPath(result);
    // The manifest's `outputPath` is where the port keeps its ROM; romdev is asked to
    // write there, and a report that names another file is moved, so the port's own
    // `--check` step finds the cartridge it is written to check.
    const rom = join(ROOT, target.rom);
    if (built.path !== rom) {
      unlinkSync(rom);
      spawnSync('mv', [built.path, rom], { cwd: ROOT });
    }
    runStep(recipe.postBuild.command, `${target.port}: post-build`);
    runStep(recipe.postBuild.verify, `${target.port}: header check`);
    const bytes = readFileSync(rom);
    const hash = sha256(bytes);
    const pin = pins.get(target.port);
    const seconds = ((Date.now() - started) / 1000).toFixed(1);
    if (pin?.romSha256 === undefined) {
      console.log(
        `${target.port}: built ${target.rom} (${bytes.length} B, sha256 ${hash}) in ${seconds}s ` +
          `— the manifest has no pin for this port, so nothing compared`,
      );
    } else if (hash !== pin.romSha256 || bytes.length !== pin.romBytes) {
      throw new Error(
        `${target.rom} is ${bytes.length} B, sha256 ${hash}, and the pin says ` +
          `${pin.romBytes} B, ${pin.romSha256}: the build is not the ROM of record`,
      );
    } else {
      console.log(
        `${target.port}: built ${target.rom} (${bytes.length} B, ${short(hash)}) in ${seconds}s ` +
          `— matches the pin, so the cart built from it is the pinned cart`,
      );
    }
  } catch (error) {
    failed += 1;
    console.error(`${target.port}: ${error.message}`);
  }
}
client.stop();
// The exit is explicit: the server's pipes stay open in its own children, so a script that
// finishes its work still has a live handle, and Node keeps the process for it.
process.exit(failed > 0 ? 1 : 0);
