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
// runs: no compiler, no emulator on this host. The SNES port is listed below but
// commented out because this repository has no SNES ROM of record; research/wasm-emulators/README.md
// says why.
import { spawn } from 'node:child_process';
import { inflateRawSync } from 'node:zlib';
import { mkdirSync, readFileSync, statSync, unlinkSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';

const ROOT = join(import.meta.dirname, '..');
const OUT = join(ROOT, 'web', 'emulators');
const SERVER = join(ROOT, 'node_modules', '.bin', 'romdevtools');
const PORT = Number(process.env.SCOUNDREL_ROMDEV_PORT ?? 7357);
const PROTOCOL = '2025-06-18';

/** What each port needs from the recompile; `platform` is romdev's core family. */
const TARGETS = [
  { port: 'gb', platform: 'gb', rom: 'gb/scoundrel.gb' },
  { port: 'gamegear', platform: 'genesis', rom: 'gamegear/scoundrel.gg' },
  // No ROM of record yet: see the research notes above.
  // { port: 'snes', platform: 'snes', rom: 'snes/scoundrel.sfc' },
];

/**
 * The MCP subset this build needs, spoken over HTTP: initialize once, keep the
 * session id the server hands back, then call tools. Responses come back as JSON
 * or as one `data:` line, which both are handled here.
 */
class McpOverHttp {
  #child;
  #session;
  #id = 0;

  async start() {
    this.#child = spawn(SERVER, ['--port', String(PORT)], { stdio: ['ignore', 'pipe', 'pipe'] });
    this.#child.stderr.resume();
    for (let attempt = 0; attempt < 60; attempt += 1) {
      try {
        const ready = await this.#request('initialize', {
          protocolVersion: PROTOCOL,
          capabilities: {},
          clientInfo: { name: 'scoundrel-build-emulators', version: '0' },
        });
        this.#session = ready.session;
        return ready;
      } catch {
        await new Promise((resolve) => setTimeout(resolve, 250));
      }
    }
    throw new Error(`romdev server never answered on port ${PORT}`);
  }

  stop() {
    this.#child.kill();
  }

  async call(name, args) {
    const response = await this.#request('tools/call', { name, arguments: args });
    if (response.result?.isError === true) {
      throw new Error(`${name}: ${response.result.content?.[0]?.text ?? 'tool error'}`);
    }
    return response.result;
  }

  async #request(method, params) {
    const id = this.#id;
    this.#id += 1;
    const reply = await fetch(`http://127.0.0.1:${PORT}/mcp`, {
      method: 'POST',
      headers: {
        'content-type': 'application/json',
        accept: 'application/json, text/event-stream',
        ...(this.#session === undefined ? {} : { 'mcp-session-id': this.#session }),
      },
      body: JSON.stringify({ jsonrpc: '2.0', id, method, params }),
    });
    const text = await reply.text();
    const body = text.startsWith('{') ? text : text.split('\n').find((line) => line.startsWith('data: '))?.slice(6);
    if (body === undefined) {
      throw new Error(`no JSON-RPC body from ${method} (HTTP ${reply.status})`);
    }
    const parsed = JSON.parse(body);
    if (parsed.error !== undefined) {
      throw new Error(`${method}: ${parsed.error.message}`);
    }
    return { session: reply.headers.get('mcp-session-id') ?? this.#session, result: parsed.result };
  }
}

/**
 * A `.wasc` is a ZIP, and this is the header the packer writes: sizes as u32 at
 * +14/+18 and the name from +26, which is four bytes earlier than a classic ZIP
 * entry. Measured on both carts (the sizes read back as exactly the compressed
 * and uncompressed byte counts the recompile reported), so these offsets are the
 * packer's, not the specification's.
 */
function cartFromWasc(path) {
  const bytes = readFileSync(path);
  if (bytes.readUInt32LE(0) !== 0x04034b50) {
    throw new Error('not a .wasc: no local file header');
  }
  const compressed = bytes.readUInt32LE(14);
  const uncompressed = bytes.readUInt32LE(18);
  const nameLength = bytes.readUInt16LE(22);
  const name = bytes.slice(26, 26 + nameLength).toString('utf8');
  const start = 26 + nameLength;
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
    arms: report.arms,
    lowered: report.lowered,
    trapped: report.trapped,
    wasmReportBytes: report.wasmBytes,
  };
}

const only = process.argv.slice(2).filter((flag) => flag.startsWith('--port='));
const wanted = only.length === 0 ? undefined : only.map((flag) => flag.slice('--port='.length));
const client = new McpOverHttp();
await client.start();
for (const target of TARGETS) {
  if (wanted !== undefined && !wanted.includes(target.port)) {
    continue;
  }
  const started = Date.now();
  try {
    const built = await buildFor(client, target);
    console.log(
      `${target.port}: ${target.rom} (${built.romBytes} B) -> web/emulators/${target.port}.wasm ` +
        `(${built.wasmBytes} B, reported ${built.wasmReportBytes}) arms ${built.arms} lowered ${built.lowered} ` +
        `trapped ${built.trapped} in ${((Date.now() - started) / 1000).toFixed(1)}s`,
    );
  } catch (error) {
    console.error(`${target.port}: ${error.message}`);
    process.exitCode = 1;
  }
}
client.stop();
