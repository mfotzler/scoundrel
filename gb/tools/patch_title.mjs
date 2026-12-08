#!/usr/bin/env node
/* Fill the Game Boy cartridge header, and print what it says.

   The build's own header pass (romdev runs a bundled rgbfix after the link) writes the Nintendo
   logo, the header checksum, the global checksum and the platform byte ($0143 = $00). It leaves the
   title window padded with $FF, and it fills the cart-size bytes with its own defaults - measured on
   this build's output: $0147 = $03 (MBC1 + RAM) and $0149 = $02 (8 KB of cartridge RAM), a cart this
   port does not have, on a build with no RAM, no battery and no MBC. Its global checksum is the sum
   of those bytes, so it goes stale the moment the header is corrected.

   gambatte tolerates all of it, so the ROM plays; it is a cart that does not say what it is, and a
   cart that claims RAM it has not got is worse than a blank one - a flash cart allocates a save for
   it, and a saver ends up writing to nothing. `--check` on a freshly built ROM says so:
   `$0149 = 0x02: the cart claims RAM it has not got`, `the global checksum is 0x7db2`.

   So the header is filled from the project, with the values this port's decisions name: DMG only
   ($0143 = $00), ROM-only ($0147 = $00), no RAM, and the title. `patch-header.js` - the script the
   forked example ships - does the writing and the checksums; this file supplies the title and prints
   the result, so the header is data in the tree, and the check is the build talking.

     node gb/tools/patch_title.mjs                # patch gb/scoundrel.gb in place
     node gb/tools/patch_title.mjs --check        # verify, write nothing
*/
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { patchGbHeader } from '../patch-header.js';

const gb = resolve(import.meta.dirname, '..');
const romPath = join(gb, 'scoundrel.gb');
const TITLE = 'SCOUNDREL'; // 11 bytes is the whole field: $0134..$013E
const checkOnly = process.argv.includes('--check');

/** The header, read back as the fields that matter. */
function header(rom) {
  const title = rom.slice(0x134, 0x13f).filter((b) => b !== 0);
  let hcs = 0;
  for (let i = 0x134; i <= 0x14c; i++) hcs = (hcs - rom[i] - 1) & 0xff;
  let gcs = 0;
  for (let i = 0; i < rom.length; i++) {
    if (i === 0x14e || i === 0x14f) continue;
    gcs = (gcs + rom[i]) & 0xffff;
  }
  return {
    bytes: rom.length,
    title: String.fromCharCode(...title),
    cgb: `0x${rom[0x143].toString(16).padStart(2, '0')}`,
    cartType: `0x${rom[0x147].toString(16).padStart(2, '0')}`,
    romSize: `0x${rom[0x148].toString(16).padStart(2, '0')}`,
    ramSize: `0x${rom[0x149].toString(16).padStart(2, '0')}`,
    licensee: `0x${rom[0x14b].toString(16).padStart(2, '0')}`,
    headerChecksum: `0x${rom[0x14d].toString(16).padStart(2, '0')}`,
    headerChecksumOk: rom[0x14d] === hcs,
    globalChecksum: `0x${((rom[0x14e] << 8) | rom[0x14f]).toString(16).padStart(4, '0')}`,
    globalChecksumOk: ((rom[0x14e] << 8) | rom[0x14f]) === gcs,
    logoOk:
      rom[0x104] === 0xce && rom[0x133] === 0x3e && rom[0x105] === 0xed && rom[0x10b] === 0x0b,
  };
}

const onDisk = new Uint8Array(readFileSync(romPath));
const before = header(onDisk);

if (checkOnly) {
  const problems = [];
  if (before.title !== TITLE) problems.push(`the title reads "${before.title}", not ${TITLE}`);
  if (before.cgb !== '0x00')
    problems.push(`$0143 = ${before.cgb}: this cart claims to be CGB aware`);
  if (before.cartType !== '0x00')
    problems.push(`$0147 = ${before.cartType}: not the ROM-only cart type`);
  if (before.ramSize !== '0x00')
    problems.push(`$0149 = ${before.ramSize}: the cart claims RAM it has not got`);
  if (!before.logoOk) problems.push('the Nintendo logo is not the canonical one');
  if (!before.headerChecksumOk) problems.push(`the header checksum is ${before.headerChecksum}`);
  if (!before.globalChecksumOk) problems.push(`the global checksum is ${before.globalChecksum}`);
  console.log(JSON.stringify(before, null, 2));
  for (const p of problems) console.log(`  FAIL  ${p}`);
  if (problems.length) process.exit(1);
  console.log(
    `  ok: ${before.bytes} bytes, DMG only, ROM only, titled ${before.title}, checksums valid.`,
  );
  process.exit(0);
}

patchGbHeader(onDisk, { title: TITLE });
writeFileSync(romPath, onDisk);
const after = header(new Uint8Array(readFileSync(romPath)));
console.log(`patched ${romPath} (${after.bytes} bytes)`);
console.log(
  `  title ${after.title}  $0143 ${after.cgb}  cart $0147 ${after.cartType}  rom $0148 ${after.romSize}  ram $0149 ${after.ramSize}`,
);
console.log(
  `  logo ${after.logoOk}  header checksum ${after.headerChecksum} ${after.headerChecksumOk}  global ${after.globalChecksum} ${after.globalChecksumOk}`,
);
if (!after.headerChecksumOk || !after.globalChecksumOk || !after.logoOk) {
  console.log('  FAIL: the patched header does not verify.');
  process.exit(1);
}
