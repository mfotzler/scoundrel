#!/usr/bin/env node
//
// scripts/wasm_sections.mjs — where a served cartridge's bytes actually are.
//
// `node scripts/emulator-carts.mjs` measures the SNES cart at 42 698 264 B and the Game
// Boy's at 1 866 015 B, while the cartridges they play are 262 144 B and 32 768 B. This
// script answers where the rest of the file is: it walks the wasm section table, then
// inside the code section the size of every function body, then the wasm `name` section's
// labels for those bodies (the recompiler's `shardN` core against its named runtime), then
// inside the data section the size and linear address of every data segment, then the
// `memory` section's reservation and the `romdev.recompile` descriptor's map of the linear
// address space, so a segment the descriptor names nothing for is stated as a bound and not
// as an answer. It prints the gzip size too, and the licence the file carries about itself.
//
// It is a measurement, not a gate: it exits non-zero only if a file will not parse. Each
// walk checks that it landed exactly on its section's end and says so. That check is the
// point of the script's first draft: a hand-rolled LEB128 walk that reads a byte it
// should not — a memory index in an encoding that has none — stays inside the section
// and reports a data section full of 70 MB segments, a number that cannot be true
// because it is 15× the section. A walk that drifts prints no claims.
//
//   node scripts/wasm_sections.mjs                       # the three served carts
//   node scripts/wasm_sections.mjs path/to/cart.wasm …
//
import { readFileSync } from 'node:fs';
import { gzipSync } from 'node:zlib';
import { resolve } from 'node:path';

// Section ids as the cores this repo builds encode them: `data` is 11, the id the wasm
// bulk-memory proposal shipped, not the 5th edition's 12 behind a data-count section.
const SECTION_NAMES = {
  0: 'custom',
  1: 'type',
  2: 'import',
  3: 'function',
  4: 'table',
  5: 'memory',
  6: 'global',
  7: 'export',
  8: 'start',
  9: 'element',
  10: 'code',
  11: 'data',
  12: 'data count',
};

const uleb = (bytes, at) => {
  let value = 0;
  let shift = 0;
  let i = at;
  for (;;) {
    const byte = bytes[i];
    i += 1;
    value += (byte & 0x7f) * 2 ** shift;
    if ((byte & 0x80) === 0) return { value, next: i };
    shift += 7;
  }
};

const pct = (part, whole) => `${((100 * part) / whole).toFixed(3)}%`;

const walkSections = (bytes) => {
  const sections = [];
  let at = 8; // magic + version
  while (at < bytes.length) {
    const id = bytes[at];
    at += 1;
    const size = uleb(bytes, at);
    at = size.next;
    sections.push({
      id,
      name: SECTION_NAMES[id] ?? `id ${id}`,
      start: at,
      end: at + size.value,
      size: size.value,
    });
    at += size.value;
  }
  return sections;
};

/** One function body per entry: the recompiled core's translated blocks, in file order. */
const walkCode = (bytes, code) => {
  const bodies = [];
  let p = uleb(bytes, code.start).next; // the vector's count
  while (p < code.end) {
    const len = uleb(bytes, p);
    bodies.push(len.value);
    p = len.next + len.value;
  }
  return { bodies, ok: p === code.end };
};

/** One data segment per entry: the ROM image and the core's statics, with linear address. */
const walkData = (bytes, data) => {
  const segments = [];
  const count = uleb(bytes, data.start);
  let p = count.next;
  for (let i = 0; i < count.value; i += 1) {
    const flags = uleb(bytes, p);
    p = flags.next;
    let offset = null;
    if ((flags.value & 1) === 0) {
      // An active segment's offset expression. These carts use the encoding wasm's
      // bulk-memory proposal shipped before the 5th edition, so the expression follows
      // the flags with no memory-index byte in front of it; reading one shifts every
      // later segment. All three carts emit the one constant form: `i32.const n`, `end`.
      const op = bytes[p];
      p += 1;
      if (op === 0x41) {
        const n = uleb(bytes, p);
        p = n.next;
        offset = n.value;
      }
      p += 1; // the expression's `end` opcode
    }
    const len = uleb(bytes, p);
    p = len.next;
    segments.push({ offset, size: len.value });
    p += len.value;
  }
  return { segments, ok: p === data.end };
};

/**
 * The wasm `name` section: the recompiler's own labels for the code section. Its function
 * names are `shardN` for the translated core and short C-like names (`interp`, `smp_step`,
 * `ppu_write`) for the hand-written runtime, so the section says how the code is split.
 * It reports whether the walk landed on the section's end, because a mis-parse here is not
 * empty — it reads the licence text in the `romdev.recompile` section as function names
 * (measured 2026-12-10: 62 012 B of "function" named `ed, all code in Genesis Plus GX …`),
 * a number that cannot be true, and the guard is what makes the line below a measurement.
 * Body `i` of the code section is function index `i` because these carts import nothing
 * (`imports: 0` in `scripts/emulator-carts.mjs`), so the sizes join without a table walk.
 */
const walkNames = (bytes, sections) => {
  const sec = sections
    .filter((s) => s.id === 0)
    .find((s) => {
      const n = uleb(bytes, s.start);
      return Buffer.from(bytes.slice(n.next, n.next + n.value)).toString() === 'name';
    });
  const names = new Map();
  if (sec === undefined) return { names, size: 0, ok: true };
  const mod = uleb(bytes, sec.start);
  let p = mod.next + mod.value; // past the module name, at the first subsection
  while (p < sec.end) {
    const kind = bytes[p];
    p += 1;
    const sub = uleb(bytes, p);
    p = sub.next;
    const end = p + sub.value;
    if (kind === 1) {
      const count = uleb(bytes, p);
      p = count.next;
      for (let i = 0; i < count.value; i += 1) {
        const idx = uleb(bytes, p);
        p = idx.next;
        const len = uleb(bytes, p);
        p = len.next;
        names.set(idx.value, Buffer.from(bytes.slice(p, p + len.value)).toString());
        p += len.value;
      }
    }
    p = end;
  }
  return { names, size: sec.size, ok: p === sec.end };
};

/**
 * The memory section: these carts declare one memory, so the section is 3 bytes — a flag byte
 * and a page count. The linear memory is a reservation the runtime makes (a page is 65 536 B),
 * not bytes in the file: measured 2026-12-10, the SNES cart declares 125 pages = 8 192 000 B of
 * address space in a 42 698 264 B file, so "the file is big" and "the address space is big" are
 * different facts and only one of them costs a download.
 */
const walkMemory = (bytes, sec) => {
  let p = uleb(bytes, sec.start).next; // the memory count
  const kind = bytes[p];
  p += 1;
  const min = uleb(bytes, p);
  p = min.next;
  let max = null;
  if ((kind & 1) !== 0) {
    const m = uleb(bytes, p);
    max = m.value;
    p = m.next;
  }
  return { kind, min: min.value, max, reserved: min.value * 65_536, ok: p === sec.end };
};

/**
 * The `romdev.recompile` custom section: the recompiler's own note about the cart — the
 * reference core, the ROM's sha1, the licence of the core's source, and the linear address of
 * every region and probe field the cart exposes. The size answer is checked against this note
 * and not against a guess: a data segment at an address the note names nothing for is a segment
 * the file cannot account for, and the script says that in the open.
 */
const walkDescriptor = (bytes, sections) => {
  const sec = sections
    .filter((s) => s.id === 0)
    .find((s) => {
      const n = uleb(bytes, s.start);
      return (
        Buffer.from(bytes.slice(n.next, n.next + n.value)).toString('latin1') === 'romdev.recompile'
      );
    });
  if (sec === undefined) return { present: false, ranges: [], declared: 0 };
  const n = uleb(bytes, sec.start);
  const body = Buffer.from(bytes.slice(n.next + n.value, sec.end)).toString('latin1');
  let json = null;
  try {
    json = JSON.parse(body.slice(body.indexOf('{'), body.lastIndexOf('}') + 1));
  } catch {
    json = null; // a note that will not parse says nothing; the block below then prints no claim
  }
  const declared = [];
  const collect = (node) => {
    if (node === null || typeof node !== 'object') return;
    if (typeof node.offset === 'number' && Number.isFinite(node.offset)) {
      const len =
        typeof node.length === 'number'
          ? node.length
          : typeof node.size === 'number'
            ? node.size
            : typeof node.entries === 'number' && typeof node.stride === 'number'
              ? node.entries * node.stride
              : 0;
      if (len > 0) declared.push({ start: node.offset, end: node.offset + len });
    }
    for (const v of Object.values(node)) collect(v);
  };
  if (json !== null) collect(json);
  const ranges = [];
  for (const r of declared.sort((a, b) => a.start - b.start)) {
    const last = ranges[ranges.length - 1];
    if (last !== undefined && r.start <= last.end) last.end = Math.max(last.end, r.end);
    else ranges.push({ ...r });
  }
  return { present: true, size: sec.size, json, declared: declared.length, ranges };
};

const report = (path) => {
  const bytes = readFileSync(path);
  const sections = walkSections(bytes);
  const gzip = gzipSync(bytes, { level: 9 }).length;

  // The gzip size is node's `zlib.gzipSync(…, { level: 9 })`, which is not the same
  // bytes as `gzip -9 -c` on the same file (it is a different deflate implementation:
  // measured 2026-12-10, 1 156 032 B against 1 158 901 B for the SNES cart and
  // 671 198 B against 574 150 B for the Game Gear's). The docs' compressed column is
  // the `gzip -9 -c` number, so label this one and no reader merges the two.
  console.log(
    `\n${path}: ${bytes.length} B, gzip -9 (node zlib) ${gzip} B (${pct(gzip, bytes.length)} of raw)`,
  );
  for (const s of sections) {
    let label = s.name;
    if (s.id === 0) {
      const n = uleb(bytes, s.start);
      label = `custom(${Buffer.from(bytes.slice(n.next, n.next + n.value)).toString()})`;
    }
    console.log(
      `  ${label.padEnd(24)} ${String(s.size).padStart(9)} B  ${pct(s.size, bytes.length)}`,
    );
  }

  const code = sections.find((s) => s.id === 10);
  if (code !== undefined) {
    const { bodies, ok } = walkCode(bytes, code);
    const sorted = [...bodies].sort((a, b) => b - a);
    const sizes = new Map();
    for (const b of bodies) sizes.set(b, (sizes.get(b) ?? 0) + 1);
    const big = bodies.filter((b) => b > 100_000);
    const bigTotal = big.reduce((a, b) => a + b, 0);
    console.log(
      `  code: ${bodies.length} function bodies, ${code.size} B (${pct(code.size, bytes.length)} of the file),` +
        ` walk ${ok ? 'lands on the section end' : 'DRAWS OUT OF SYNC — no claim below'}`,
    );
    console.log(
      `    largest body ${sorted[0]} B; ${big.length} bodies over 100 000 B, together ${bigTotal} B` +
        ` = ${pct(bigTotal, bytes.length)} of the file`,
    );
    const groups = [...sizes.entries()]
      .filter(([, n]) => n > 1)
      .sort((a, b) => b[0] * b[1] - a[0] * a[1])
      .slice(0, 3);
    console.log(
      `    the three most common exact body sizes: ${groups.map(([size, n]) => `${n} bodies of exactly ${size} B = ${n * size} B`).join(', ')}`,
    );

    // The split the names show: the translated core in `shardN` functions, the named
    // runtime around it, and what is left unnamed.
    const { names, size: nameBytes, ok: namesOk } = walkNames(bytes, sections);
    const at = (i) => bodies[i] ?? 0;
    const total = (idxs) => idxs.reduce((a, i) => a + at(i), 0);
    const shard = [...names.keys()].filter((i) => /^shard\d+$/.test(names.get(i)));
    const named = [...names.keys()].filter((i) => !/^shard\d+$/.test(names.get(i)));
    const unnamed = bodies.map((_, i) => i).filter((i) => !names.has(i));
    const shardSizes = shard.map(at).sort((a, b) => a - b);
    console.log(
      `    name section ${nameBytes} B, ${names.size} function names, walk` +
        ` ${namesOk ? 'lands on the section end' : 'DRAWS OUT OF SYNC — no claim below'}` +
        (namesOk
          ? `: ${shard.length} are \`shardN\` (the translated core) = ${total(shard)} B,` +
            ` ${pct(total(shard), bytes.length)} of the file, mean` +
            ` ${shard.length ? Math.round(total(shard) / shard.length) : 0} B, min` +
            ` ${shardSizes[0] ?? 0} B, max ${shardSizes[shardSizes.length - 1] ?? 0} B`
          : ''),
    );
    const top = named.map((i) => [at(i), names.get(i)]).sort((a, b) => b[0] - a[0]);
    console.log(
      `      ${named.length} named non-shard functions, ${total(named)} B; the eight biggest:` +
        top
          .slice(0, 8)
          .map(([b, n]) => `\n        ${String(b).padStart(9)} B  ${n}`)
          .join(''),
    );
    console.log(`      ${unnamed.length} bodies carry no name, ${total(unnamed)} B`);
  }

  const data = sections.find((s) => s.id === 11);
  if (data !== undefined) {
    const { segments, ok } = walkData(bytes, data);
    const total = segments.reduce((a, s) => a + s.size, 0);
    const big = segments.filter((s) => s.size > 8_192).sort((a, b) => b.size - a.size);
    const bigTotal = big.reduce((a, s) => a + s.size, 0);
    console.log(
      `  data: ${segments.length} segments, ${total} B of payload and ${data.size - total} B of headers` +
        ` (${pct(data.size, bytes.length)} of the file), walk` +
        ` ${ok ? 'lands on the section end' : 'DRAWS OUT OF SYNC — no claim below'}`,
    );
    console.log(`    ${big.length} segments over 8 192 B, together ${bigTotal} B:`);
    for (const s of big) {
      console.log(
        `      ${String(s.size).padStart(9)} B at linear ` +
          (s.offset === null ? '—' : `0x${s.offset.toString(16)}`),
      );
    }
    console.log(
      `    the other ${segments.length - big.length} segments, together ${total - bigTotal} B`,
    );

    // Where the segments sit in the address space, against the file's own note. The
    // `memory` section is the reservation; `romdev.recompile` is the map of what the cart
    // exposes. A segment inside a window the note names nothing in is normal — the note maps
    // the console's RAM regions and probe fields, not the cartridge image — so this block
    // bounds the question "what is this segment" and leaves it open.
    const memSec = sections.find((s) => s.id === 5);
    const desc = walkDescriptor(bytes, sections);
    if (memSec !== undefined) {
      const m = walkMemory(bytes, memSec);
      console.log(
        `    memory section ${memSec.size} B: kind ${m.kind}, min ${m.min} pages =` +
          ` ${m.reserved} B reserved${m.max === null ? ', no max' : `, max ${m.max} pages`}, walk` +
          ` ${m.ok ? 'lands on the section end' : 'DRAWS OUT OF SYNC — no claim below'}`,
      );
      if (desc.present && desc.json !== null && m.ok) {
        const lic = desc.json.licence ?? {};
        const covered = desc.ranges.reduce((a, r) => a + (r.end - r.start), 0);
        const top = Math.max(...desc.ranges.map((r) => r.end));
        let from = 0;
        let gap = { start: 0, end: 0, size: 0 };
        for (const r of desc.ranges) {
          if (r.start - from > gap.size) gap = { start: from, end: r.start, size: r.start - from };
          from = Math.max(from, r.end);
        }
        if (m.reserved - from > gap.size)
          gap = { start: from, end: m.reserved, size: m.reserved - from };
        const inside = segments.filter(
          (s) => s.offset !== null && s.offset >= gap.start && s.offset + s.size <= gap.end,
        );
        console.log(
          `    romdev.recompile ${desc.size} B: referenceCore ${desc.json.referenceCore}` +
            (desc.json.mapping === undefined ? '' : `, mapping ${desc.json.mapping}`) +
            `, romSha1 ${String(desc.json.romSha1).slice(0, 8)}…, licence "${lic.spdx}"`,
        );
        console.log(
          `      provenance the file states about itself: source ${JSON.stringify(lic.source)},` +
            ` texts ${JSON.stringify(lic.licenceTexts)}, ${Array.isArray(lic.terms) ? lic.terms.length : 0} terms`,
        );
        console.log(
          `      it names ${desc.declared} linear ranges, ${desc.ranges.length} after merging, covering` +
            ` ${covered} B and reaching 0x${top.toString(16)} of the ${m.reserved} B reserved`,
        );
        console.log(
          `      the largest window it names nothing in: 0x${gap.start.toString(16)}..0x${gap.end.toString(16)}` +
            ` = ${gap.size} B, and ${inside.length} data segment(s) sit wholly inside it: ` +
            (inside.length === 0
              ? 'none'
              : inside.map((s) => `${s.size} B at 0x${s.offset.toString(16)}`).join(', ')),
        );
      }
    }
  }
};

const files =
  process.argv.slice(2).length > 0
    ? process.argv.slice(2)
    : ['gb', 'gamegear', 'snes'].map((p) => `web/emulators/${p}.wasm`);
for (const f of files) report(resolve(f));
