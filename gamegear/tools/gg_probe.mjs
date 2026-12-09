#!/usr/bin/env node
/* The layout report, decoded off the cartridge.

   The gate's reader. It decodes a **dump** of the probe's page - the bytes the emulator read at
   $D100 - and prints every field **through the offsets the cartridge published in `off_probe`**,
   because the offsets in a comment are a claim: SDCC packs a struct where a host compiler pads it,
   and a table written by hand goes stale the day a field is added. The published table is the
   cartridge's own answer to "where is your `frames` counter", so a field that moves in the struct is
   read in the right place by this file the same day, and a field the cartridge does not publish
   reads as `no offset`, out loud.

   romdev is an MCP session and not a host process, so the dumps come from the emulator session and
   the numbers come from here:

     memory({op:'read', region:'system_ram', offset:0x1100, length:512,
             outputPath:'gamegear/build/probe.bin'})
     memory({op:'read', region:'system_ram', offset:0x1b00, length:128,
             outputPath:'gamegear/build/state.bin'})
     node gamegear/tools/gg_probe.mjs gamegear/build/probe.bin --state gamegear/build/state.bin

   `--state` decodes the state page at the offsets the probe publishes - the same bytes the screens
   draw from - and adds the deck and room sums, which is the cartridge's statement that a game was
   dealt: 44 packed card bytes, 4 964.

   A dump is a snapshot of the emulator's RAM, so the emulator has to be asked to run before each
   one: `frame({op:'step', frames:N})`, then the read. The reads are live - measured, `frames`
   marching 35, 135, 223 across three reads with steps between them - so a counter that does not
   move is the cartridge and not the reader. That is how the vblank defect was found: the page froze
   at 166 while the CPU parked in the flag poll, and the emulator kept drawing.
*/
import { readFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const PROBE_RAM = 0xd100;
const STATE_RAM = 0xdb00;
const MAGIC = 0x4747;

/** The published offset table's entries, in gg_layout.h's documented order: the index, the name, and
 *  what it is. `u8`/`u16` is a field of the probe page; `off` is the `off[14]` array's own byte
 *  offset in the page, and the state fields' byte offsets live in that array - which is why the
 *  `state_*` rows below are the probe's own copies, read at the cartridge's numbers, and the state
 *  page is decoded at the same published offsets. */
const ENTRIES = [
  ['frames', 'u16'],
  ['paints', 'u16'],
  ['idle_frames', 'u16'],
  ['widest', 'u16'],
  ['map_flush_bytes', 'u16'],
  ['sat_flushes', 'u16'],
  ['rows_dirty', 'u16'],
  ['rows_sent', 'u16'],
  ['map_start_line', 'u8'],
  ['map_end_line', 'u8'],
  ['flush_entry_line', 'u8'],
  ['sat_entry_line', 'u8'],
  ['flush_outside', 'u16'],
  ['tile_bytes', 'u16'],
  ['palette_bytes', 'u16'],
  ['probe_size', 'u16'],
  ['state_size', 'u16'],
  ['status_size', 'u16'],
  ['map_ram', 'u16'],
  ['map_bytes', 'u16'],
  ['sat_ram', 'u16'],
  ['probe_addr', 'u16'],
  ['map_addr', 'u16'],
  ['sat_addr', 'u16'],
  ['game_addr', 'u16'],
  ['state_ptr', 'u16'],
  ['state_boot_match', 'u8'],
  ['state_ptr_size', 'u8'],
  ['data_start', 'u16'],
  ['data_len', 'u16'],
  ['off[14]', 'off'],
  ['state_health', 'u16'],
  ['state_deck_length', 'u16'],
  ['state_room_length', 'u16'],
  ['state_seed', 'u16'],
  ['state_deck_sum', 'u16'],
  ['state_room_sum', 'u16'],
  ['state_status', 'u16'],
  ['state_attached', 'u16'],
  ['state_engaged', 'u16'],
  ['state_score', 'u16'],
  ['vblank_line', 'u8'],
  ['pad_last', 'u8'],
  ['first_arg', 'u8'],
  ['have_snapshot', 'u8'],
  ['why', 'u8'],
  ['why_index', 'u8'],
  ['map_dropped', 'u16'],
  ['sat_bytes', 'u16'],
  ['frames_ms_sum', 'u16'],
  ['map_overflow_bytes', 'u16'],
  ['state_attached_byte', 'u16'],
  ['vblank_waits', 'u16'],
  ['vblank_spins', 'u16'],
  ['vblank_spin_last', 'u16'],
  ['vblank_spin_max', 'u16'],
  ['vblank_status', 'u8'],
  ['sat_dirty', 'u8'],
];

/** The OFF_* list, in gg_layout.h's order: the state's fields the probe publishes offsets for. */
const OFF_NAMES = [
  'player.health',
  'player.weapon_card',
  'player.attached',
  'player.attached_count',
  'room',
  'room_length',
  'deck',
  'deck_length',
  'status',
  'score',
  'must_complete_room',
  'potion_used_this_room',
  'engaged',
  'engaged_count',
];

const hex = (v, width = 4) => `0x${v.toString(16).padStart(width, '0')}`;

function readBytes(path) {
  const text = readFileSync(path, 'utf8');
  const trimmed = text.trim();
  if (trimmed.startsWith('{')) {
    /* A JSON dump: {hex: "..."} or {bytes: [...]}, the shapes romdev's memory tool answers with. */
    const j = JSON.parse(trimmed.slice(0, trimmed.lastIndexOf('}') + 1));
    if (typeof j.hex === 'string') return Buffer.from(j.hex, 'hex');
    if (Array.isArray(j.bytes)) return Buffer.from(j.bytes);
    throw new Error(`${path}: a JSON dump with neither hex nor bytes`);
  }
  if (/^[0-9a-fA-F\s]+$/.test(trimmed) && trimmed.length % 2 === 0)
    return Buffer.from(trimmed, 'hex');
  return readFileSync(path); /* a raw byte dump */
}

const args = process.argv.slice(2);
const json = args.includes('--json');
const flag = (name) => {
  const i = args.indexOf(name);
  return i >= 0 ? resolve(args[i + 1]) : null;
};
const stateFlag = args.indexOf('--state');
const probePath = args.find(
  (a, i) => !a.startsWith('--') && !(stateFlag >= 0 && i === stateFlag + 1),
);
if (!probePath) {
  console.error('usage: gg_probe.mjs <probe-dump> [--state <state-dump>] [--json]');
  process.exit(2);
}
const probe = readBytes(resolve(probePath));
const state = flag('--state') ? readBytes(flag('--state')) : null;

const magic = probe[0] | (probe[1] << 8);
const offProbe = [];
for (let i = 0; i < ENTRIES.length; i++) offProbe[i] = probe[2 + i * 2] | (probe[3 + i * 2] << 8);

const u8 = (at) => probe[at];
const u16 = (at) => probe[at] | (probe[at + 1] << 8);

const fields = {};
for (const [index, [name, kind]] of ENTRIES.entries()) {
  const at = offProbe[index];
  if (!at) {
    fields[name] = null;
    continue;
  }
  if (kind === 'u8') fields[name] = u8(at);
  else if (kind === 'u16') fields[name] = u16(at);
  else if (kind === 'off') fields[name] = OFF_NAMES.map((n, i) => [n, u16(at + i * 2)]);
  /* The `state_*` fields are the probe's own copies of the state's numbers, written by ui.c off the
     page at STATE_RAM. The state's field *offsets* are published in `off[14]`, entry 30, so the page
     the gate decodes and the numbers the page publishes are the same bytes read the same way. Two
     spellings of one field are kept side by side - `state_attached` as the member and
     `state_attached_byte` as the byte at `off[3]` - to catch a port that disagrees between them. */
  else fields[name] = fields[name] ?? null;
}

const published = {
  magic: hex(magic),
  magicOk: magic === MAGIC,
  probeSize: fields.probe_size,
  stateSize: fields.state_size,
  statusSize: fields.status_size,
  ptrSize: fields.state_ptr_size,
  bootMatch: fields.state_boot_match,
  mapRam: fields.map_ram === undefined ? null : hex(fields.map_ram),
  mapAddr: fields.map_addr === undefined ? null : hex(fields.map_addr),
  satRam: fields.sat_ram === undefined ? null : hex(fields.sat_ram),
  satAddr: fields.sat_addr === undefined ? null : hex(fields.sat_addr),
  probeAddr: fields.probe_addr === undefined ? null : hex(fields.probe_addr),
  gameAddr: fields.game_addr === undefined ? null : hex(fields.game_addr),
  statePtr: fields.state_ptr === undefined ? null : hex(fields.state_ptr),
  dataStart: fields.data_start === undefined ? null : hex(fields.data_start),
  dataStartAddr:
    fields.data_start ?? 0 /* the number, for arithmetic: the hex spelling is a string */,
  dataLen: fields.data_len,
  off: fields['off[14]'],
};

const counters = Object.fromEntries(
  Object.entries(fields).filter(
    ([name, v]) => v !== null && !Array.isArray(v) && !(name in published),
  ),
);

/* The ABI, read out of the one file that states it: `common/src/game/scoundrel_abi.h`.

   Three legs hold a field offset up. The **header** publishes the fourteen numbers and asserts, at
   compile time on all three cartridge compilers, that they add up (each is the one before it plus a
   `sizeof` or an array length, and the last field ends at the state's size). The **cartridge**
   measures the absolute positions at boot - `off_probe` is every field's address taken off a null
   pointer - and publishes them on the probe page. This file is the third leg: it compares the two
   answers, field by field, on the silicon. A header that adds up and a cartridge that agrees is the
   whole claim; drop the third leg and a header can be self-consistent about a layout the compiler
   never made.

   The order is the contract: `SC_OFF_LIST`, `OFF_*` in gg_layout.h, the probe's `off[14]`, and the
   list below are the same fourteen fields in the same order, which is why an index comparison is
   meaningful. A mismatch exits 1, so a caller that ignores the text still cannot ignore the gate. */
const ABI_HEADER = resolve(
  dirname(fileURLToPath(import.meta.url)),
  '../../common/src/game/scoundrel_abi.h',
);

function readAbi() {
  const text = readFileSync(ABI_HEADER, 'utf8');
  const offsets = [...text.matchAll(/^#define SC_OFF_(\w+) (\d+)u$/gm)].map((m) => [m[1], +m[2]]);
  const size = (name) =>
    Number((text.match(new RegExp(`^#define ${name} (\\d+)u$`, 'm')) || [])[1]);
  return { offsets, stateSize: size('SC_STATE_SIZE') };
}

const abi = readAbi();
const abiMismatches = [];
if (abi.offsets.length !== published.off.length) {
  abiMismatches.push(
    `the header publishes ${abi.offsets.length} offsets, the cartridge ${published.off.length}`,
  );
}
const abiPairs = published.off.map(([cartName, cartValue], i) => {
  const [headerName, headerValue] = abi.offsets[i] ?? ['?', undefined];
  if (headerValue !== cartValue)
    abiMismatches.push(`${headerName}: header ${headerValue}, cartridge ${cartValue}`);
  return [cartName, headerName, cartValue, headerValue];
});
for (const [what, cart, header] of [
  ['sizeof(game_state_t)', published.stateSize, abi.stateSize],
  ['sizeof(game_status_t)', published.statusSize, 1],
  ['sizeof(void *)', published.ptrSize, 2],
])
  if (cart !== header) abiMismatches.push(`${what}: header ${header}, cartridge ${cart}`);

const abiView = {
  header: 'common/src/game/scoundrel_abi.h',
  offsets: abiPairs.map(
    ([cartName, headerName, cart, header]) => `${headerName} ${cart}/${header}`,
  ),
  ok: abiMismatches.length === 0,
  mismatches: abiMismatches,
};

/* The state page, decoded at the offsets the cartridge publishes. */
let stateView = null;
if (state) {
  const at = Object.fromEntries(fields['off[14]']);
  const g = (name) => state[at[name]];
  const deckLen = g('deck_length');
  const roomLen = g('room_length');
  const deck = state.slice(at.deck, at.deck + deckLen);
  const room = state.slice(at.room, at.room + roomLen);
  const sum = (b) => b.reduce((a, v) => a + v, 0);
  const cards = (b) =>
    [...b].map((v) => {
      const suit = 'SHDC'[(v >> 6) & 3];
      const rank = (v & 0x3f) + 2;
      return `${rank <= 11 ? rank : ['J', 'Q', 'K'][rank - 12]}${suit}`;
    });
  stateView = {
    health: g('player.health'),
    weaponCard: g('player.weapon_card'),
    attachedCount: g('player.attached_count'),
    deckLength: deckLen,
    roomLength: roomLen,
    status: g('status'),
    score: state[at.score] | (state[at.score + 1] << 8) | 0,
    engagedCount: g('engaged_count'),
    deckSum: sum(deck),
    roomSum: sum(room),
    cardsInPlay: deckLen + roomLen + g('engaged_count'),
    deckHex: deck.subarray(0, 8).toString('hex'),
    roomCards: cards(room).join(' '),
  };
  stateView.total = stateView.deckSum + stateView.roomSum;
}

if (json) {
  console.log(
    JSON.stringify({ probePath, published, counters, abi: abiView, state: stateView }, null, 2),
  );
} else {
  console.log(`layout probe at ${hex(PROBE_RAM)}, ${probe.length} bytes dumped`);
  console.log(
    `  magic ${published.magic}${published.magicOk ? '' : '  (NOT 0x4747: the page is not a report)'}   ` +
      `probe_size ${published.probeSize}   state_size ${published.stateSize}   ` +
      `status_size ${published.statusSize}   sizeof(void*) ${published.ptrSize}   boot_match ${published.bootMatch}`,
  );
  console.log(
    `  pages  probe ${published.probeAddr}  map ${published.mapAddr} (declared ${published.mapRam})  ` +
      `sat ${published.satAddr} (declared ${published.satRam})  state ${published.gameAddr} / ptr ${published.statePtr}`,
  );
  console.log(
    `  linker  _DATA ${published.dataStart} + ${published.dataLen}   ` +
      `clears to ${hex(published.dataStartAddr + (published.dataLen || 0))}`,
  );
  console.log(`  offsets  ${published.off.map(([n, v]) => `${n} ${v}`).join(', ')}`);
  console.log(
    `  abi  ${abiView.header}: ${abiView.offsets.length} published offsets vs the cartridge's ` +
      `${published.off.length} - ${abiView.ok ? 'match' : 'MISMATCH'}`,
  );
  console.log(`       ${abiView.offsets.join('  ')}`);
  for (const m of abiView.mismatches) console.log(`       defect: ${m}`);
  console.log('  frame');
  for (const k of [
    'frames',
    'paints',
    'idle_frames',
    'map_flush_bytes',
    'sat_flushes',
    'sat_bytes',
    'rows_dirty',
    'rows_sent',
    'map_start_line',
    'map_end_line',
    'flush_entry_line',
    'sat_entry_line',
    'flush_outside',
    'map_dropped',
    'map_overflow_bytes',
    'tile_bytes',
    'palette_bytes',
    'widest',
    'vblank_line',
    'pad_last',
    'why',
    'why_index',
    'have_snapshot',
    'first_arg',
    'frames_ms_sum',
    'vblank_waits',
    'vblank_spins',
    'vblank_spin_last',
    'vblank_spin_max',
    'vblank_status',
    'sat_dirty',
  ])
    console.log(`    ${k.padEnd(19)} ${fields[k] ?? 'no offset'}`);
  console.log('  engine, as the cartridge reads it');
  for (const k of [
    'state_health',
    'state_deck_length',
    'state_room_length',
    'state_seed',
    'state_deck_sum',
    'state_room_sum',
    'state_status',
    'state_attached',
    'state_attached_byte',
    'state_engaged',
    'state_score',
  ])
    console.log(`    ${k.padEnd(19)} ${fields[k] ?? 'no offset'}`);
  if (stateView) {
    console.log(`  state page at ${hex(STATE_RAM)}, decoded at the published offsets`);
    for (const [k, v] of Object.entries(stateView)) console.log(`    ${k.padEnd(12)} ${v}`);
  }
}

/* The gate: a decoder that prints a mismatch and exits 0 asks its caller to read the text, and a
   caller that skims the text is every caller. A non-zero exit is the part a script cannot skip. */
if (!abiView.ok) process.exit(1);
