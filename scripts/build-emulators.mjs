#!/usr/bin/env node
// Build the carts the web frontend runs the console ports in. Each port's ROM of
// record goes through romdev's static recompile, and the `cart.wasm` inside the
// result is written where the site serves it. This is the CI step: the bytes stay
// out of the repository, and `scripts/emulator-carts.mjs --check` is the gate that
// says what CI produced is what this project measured.
//
//   node scripts/build-emulators.mjs                # every port that can build here
//   node scripts/build-emulators.mjs --port=gb      # one port
//
// romdev exposes the recompile only through its tool surface, so this file starts the
// bundled MCP server on its own port and speaks MCP over HTTP to it. Nothing else
// runs: no compiler, no emulator on this host.
//
// A port is added by adding one line to `TARGETS` plus a way to get its ROM of record.
// A target whose ROM is not on disk is reported and skipped rather than failed, which
// is the normal case for the SNES port on a plain Linux box: its 65816 C compiler
// (816-tcc, shipped inside PVSnesLib) runs in the container `snes/tools/Containerfile`
// builds, and romdev has no 65816 C compiler at all — `platform({op:'toolchains'})`
// lists `asar` for SNES, an assembler, and that is the whole of it.
import { inflateRawSync } from 'node:zlib';
import { existsSync, mkdirSync, readFileSync, statSync, unlinkSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { McpOverHttp } from './mcp-over-http.mjs';

const ROOT = join(import.meta.dirname, '..');
const OUT = join(ROOT, 'web', 'emulators');
const SERVER = join(ROOT, 'node_modules', '.bin', 'romdevtools');
const PORT = Number(process.env.SCOUNDREL_ROMDEV_PORT ?? 7357);
const SESSION = 'scoundrel-build-emulators';

/**
 * The ports a cart can be built for. `platform` is the id romdev's *recompile* takes
 * — the port's own id, exactly as `gb/MENTAL_MODEL.md:366` and
 * `gamegear/MENTAL_MODEL.md:204` write it — not the core family the verification
 * tools want (`loadMedia` refuses `gamegear` and asks for `genesis`). Sending
 * `genesis` here is a `read out of bounds: offset=0 len=65536 size=8192`: the
 * recompile takes the wrong RAM shape for a 32 KB cartridge and never names the
 * platform it meant.
 *
 * A target whose ROM is missing is skipped with a line saying so (see the loop at the
 * bottom), so this runs on a machine that has not built every port.
 */
const TARGETS = [
  { port: 'gb', platform: 'gb', rom: 'gb/scoundrel.gb' },
  { port: 'gamegear', platform: 'gg', rom: 'gamegear/scoundrel.gg' },
  // The ROM comes from the container (`./snes/tools/snes.sh rom`); where that has not
  // run, this target is skipped and the site serves the two carts that did build.
  { port: 'snes', platform: 'snes', rom: 'snes/scoundrel.sfc' },
];

/**
 * A `.wasc` is a ZIP whose entry name is `cart.wasm`. The packer's header puts the
 * compressed and uncompressed sizes as u32 at +18 and +22, the name length as u16 at
 * +26 and the name from +30, with method 8 (deflate) at +8. Read from both carts'
 * bytes (each size reads back as exactly the compressed/uncompressed counts the recompile
 * reports), so these offsets are the packer's, not the specification's.
 */
function cartFromWasc(path) {
  const bytes = readFileSync(path);
  if (bytes.readUInt32LE(0) !== 0x04034b50) {
    throw new Error('not a .wasc: no local file header');
  }
  const compressed = bytes.readUInt32LE(18);
  const uncompressed = bytes.readUInt32LE(22);
  const nameLength = bytes.readUInt16LE(26);
  const name = bytes.slice(30, 30 + nameLength).toString('utf8');
  const start = 30 + nameLength;
  const entry = bytes.slice(start, start + compressed);
  if (name !== 'cart.wasm') {
    throw new Error(`first entry is ${name}, not cart.wasm`);
  }
  const wasm = bytes.readUInt8(8) === 8 ? inflateRawSync(entry) : entry;
  if (wasm.length !== uncompressed) {
    throw new Error(`${name}: inflated ${wasm.length} bytes, header says ${uncompressed}`);
  }
  return wasm;
}

async function buildFor(client, target) {
  const rom = join(ROOT, target.rom);
  const wasc = join(OUT, `${target.port}.wasc`);
  mkdirSync(OUT, { recursive: true });
  // A `.wasc` left behind by an interrupted run is read as the new one, and the recompile
  // overwrites it only when it gets that far: measured here, a run that was killed left a
  // packer file whose first entry is not `cart.wasm`, and the next run failed on it.
  if (existsSync(wasc)) {
    unlinkSync(wasc);
  }
  const result = await client.call('disasm', {
    target: 'recompile',
    emit: 'wasmcart',
    platform: target.platform,
    path: rom,
    outputPath: wasc,
  });
  const report = result.structuredContent ?? JSON.parse(result.content[0].text);
  if (report.error !== undefined) {
    throw new Error(report.error);
  }
  const wasm = cartFromWasc(wasc);
  unlinkSync(wasc);
  const destination = join(OUT, `${target.port}.wasm`);
  writeFileSync(destination, wasm);
  return {
    romBytes: statSync(rom).size,
    wasmBytes: wasm.length,
    // Whatever the recompile says about its own translation, passed through rather
    // than renamed: the counts that matter (lowered vs trapped arms) live in the
    // report's own shape, and this script is not going to guess at it.
    report,
  };
}

const only = process.argv.slice(2).filter((flag) => flag.startsWith('--port='));
const reportAll = process.argv.slice(2).includes('--report');
const wanted = only.length === 0 ? undefined : only.map((flag) => flag.slice('--port='.length));
const runnable = [];
for (const target of TARGETS) {
  if (wanted !== undefined && !wanted.includes(target.port)) {
    continue;
  }
  if (!existsSync(join(ROOT, target.rom))) {
    console.log(`${target.port}: skipped, no ROM of record at ${target.rom}`);
    continue;
  }
  runnable.push(target);
}
if (runnable.length === 0) {
  console.log('nothing to build: no ROM of record for the ports listed in TARGETS');
  process.exit(0);
}
const client = new McpOverHttp({
  server: SERVER,
  port: PORT,
  session: SESSION,
  client: 'scoundrel-build-emulators',
});
await client.start();
for (const target of runnable) {
  if (wanted !== undefined && !wanted.includes(target.port)) {
    continue;
  }
  const started = Date.now();
  try {
    const built = await buildFor(client, target);
    console.log(
      `${target.port}: ${target.rom} (${built.romBytes} B) -> web/emulators/${target.port}.wasm ` +
        `(${built.wasmBytes} B) in ${((Date.now() - started) / 1000).toFixed(1)}s`,
    );
    if (reportAll) {
      console.log(`${target.port}: recompile report: ${JSON.stringify(built.report)}`);
    }
  } catch (error) {
    console.error(`${target.port}: ${error.message}`);
    process.exitCode = 1;
  }
}
client.stop();
// Explicit, and for the same reason as `roms-of-record.mjs`: the server's stdio pipes are
// inherited by its children, so a finished script can still be holding a live handle.
process.exit(process.exitCode ?? 0);
