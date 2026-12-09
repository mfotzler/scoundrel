#!/usr/bin/env node
/* Fill the Game Gear cartridge header, and print what it says.

   The header a Mark III / Master System / Game Gear cartridge carries is 16 bytes at $7FF0. Its
   fields are fixed, and the 8-bit layout is not the Mega Drive's: genesis_plus_gx reads it as (its
   `core/cart_hw/../../loadrom.c`, `getrominfo`, the branch taken when the system is not 16-bit):

       rominfo.checksum = romheader[offset + 0x0a] | (romheader[offset + 0x0b] << 8);
       switch (romheader[offset + 0x0f] >> 4)   -> country  (3 SMS JP, 4 SMS Export,
                                                             5 GG Japan, 6 GG Export,
                                                             7 GG International)
       switch (romheader[offset + 0x0f] & 0x0F) -> checksum range / ROM size (C = 32 KiB, 0-$7FF0)

   So the layout, in the order the fields appear:

     $7FF0..$7FF7  "TMR SEGA"        the copyright string
     $7FF8/$7FF9   reserved          carts carry 00 00, 20 20 or FF FF
     $7FFA/$7FFB   checksum, LITTLE-endian (low byte first)
     $7FFC/$7FFD   product code, the low two BCD digits big-endian
     $7FFE         product code's next digit in the high nibble, version in the low nibble
     $7FFF         country in the high nibble, checksum range (ROM size) in the low nibble

   A first version of this tool had the layout wrong, and the byte dump of the cartridge it
   produced is the evidence: `$7FFA 0x58  $7FFB 0xB4  $7FFC 0xB7  $7FFD 0x58`. The checksum was
   written **big-endian at $7FFB/$7FFC**, the Mega Drive's order at the Mega Drive's offset, so the
   field the 8-bit reader sums came out 0xB458 - a value the build's header step had also never
   computed - and the product code came out `B7 58`, digits that are not BCD. The "88" signature was
   put one byte too far apart: $7FFA and $7FFD, when the pair lives in the checksum field, $7FFA and
   $7FFB. Nothing in this port's measurements noticed, because the core boots a Game Gear image by
   file extension and checks no header checksum for it; the reader that notices is a BIOS, a header
   reader, or a hardware cart.

   What goes in the checksum field, for a Game Gear cartridge: the `88` marker, $58 $58. That is
   what Game Gear carts carry there - the Game Gear boot ROM checks neither the string nor the sum
   (the export Master System BIOS checks both, and wants country 4, so it is not the BIOS a Game
   Gear cartridge is written for), and the two ASCII `8` bytes in the field a loader reads as the
   checksum are how a loader with no extension to go by tells a Game Gear cart from a Master System
   one. The real sum over the range the size nibble names - $0000..$7FF0 for 32 KiB - is computed
   and printed as information, with the slot and bank sums, for the reader who is about to check
   this cart on hardware and needs to know which of the two they are being shown. This tool stores
   the marker and says so in this paragraph; a cart that wants a sum instead is one flag away.

   The one byte the port will not touch is $7FFF: region 7 (Game Gear, International), size C
   (32 KiB). That is what the build writes, and every measurement in this port is from the image
   that byte boots: with an SMS region nibble the same code draws dark and mis-cropped, because the
   core is then emulating different hardware. The boot is re-checked after every patch for the same
   reason. The core's own Game Gear crop is the geometry the layout is built on, and it is in the
   same source: for a Game Gear image at 192 lines, `bitmap.viewport.y = (144 - 192) / 2`, i.e.
   lines 24..167 of the rendered frame, and 48..207 across - `VIS_ROW0` 3 and `VIS_COL0` 6 in
   `src/ui/gg/gg_layout.h`, measured, and the mode bits of the init (`(R0 & 0x06) | (R1 & 0x18)` =
   0x12) are the 192-line case of the same function.

     node gamegear/tools/gg_header.mjs              # patch gamegear/scoundrel.gg in place
     node gamegear/tools/gg_header.mjs --check      # verify, write nothing
     node gamegear/tools/gg_header.mjs --sum        # store the real sum in $7FFA/$7FFB, not 88
     node gamegear/tools/gg_header.mjs build/x.gg   # the same, on another image
 */
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const gg = resolve(import.meta.dirname, '..');
/* A ROM path may be given, for checking an image in build/; the default is the cart in the tree. */
const given = process.argv.slice(2).find((a) => !a.startsWith('--'));
const path = given ? resolve(given) : join(gg, 'scoundrel.gg');
const checkOnly = process.argv.includes('--check');
/* --sum stores the sum over $0000..$7FF0 where the marker goes, for a cart that wants a checksum
   more than a marker. The default stores the marker, which is what a Game Gear cart carries. */
const storeSum = process.argv.includes('--sum');

const TMR = 'TMR SEGA';
/* $58 = '8': the pair of ASCII 8 bytes a Game Gear cartridge carries in its checksum field. */
const GG_MARKER = 0x58;
const COUNTRY_GG = 0x7; /* $7FFF high nibble: Game Gear, International. Every measurement boots it */
const RANGE_32K = 0xc; /* $7FFF low nibble: the checksum range 0-$7FF0, i.e. a 32 KiB cartridge */
const PRODUCT = [0x00, 0x00, 0x00]; /* $7FFC/$7FFD/$7FFE: no product code, version 0. Homebrew */

/** The sums over the image's own bytes, the checksum pair counted as zero.
 *  `range` is the one the size nibble C names ($0000..$7FF0 inclusive); the header above it is
 *  outside the range, so the marker and the product code are not in the sum. `whole` is every byte
 *  of the padded image. `slots` is the hardware's - the slots $8000-$BFFF, $C000-$FFFF and
 *  $4000-$7FFF, which on a 32 KiB image are the second 16 KiB and its mirrors, under the mapping
 *  genesis_plus_gx is measured to use. `second` and `first` are the two banks once each. */
function sums(rom) {
  const skip = (i) => i === 0x7ffa || i === 0x7ffb;
  const sum = (from, to, passes = 1) => {
    let t = 0;
    for (let p = 0; p < passes; p++) for (let i = from; i < to; i++) if (!skip(i)) t += rom[i];
    return t & 0xffff;
  };
  return {
    range: sum(0, 0x7ff1),
    whole: sum(0, rom.length),
    slots: sum(0x4000, 0x8000, 3),
    second: sum(0x4000, 0x8000),
    first: sum(0, 0x4000),
  };
}

/** The header, read back as the fields the 8-bit layout says they are. */
function header(rom) {
  const sum = sums(rom);
  const hex = (v) => `0x${v.toString(16).padStart(2, '0')}`;
  const checksum = rom[0x7ffa] | (rom[0x7ffb] << 8); /* little-endian, as the core reads it */
  return {
    bytes: rom.length,
    tmr: String.fromCharCode(...rom.slice(0x7ff0, 0x7ff8)),
    reserved: `${hex(rom[0x7ff8])} ${hex(rom[0x7ff9])}`,
    checksum: `0x${checksum.toString(16).padStart(4, '0')}`,
    checksumLow: hex(rom[0x7ffa]),
    checksumHigh: hex(rom[0x7ffb]),
    marker: rom[0x7ffa] === GG_MARKER && rom[0x7ffb] === GG_MARKER,
    product: `${hex(rom[0x7ffc])} ${hex(rom[0x7ffd])} ${hex(rom[0x7ffe] >> 4)}`,
    version: rom[0x7ffe] & 0x0f,
    country: hex(rom[0x7fff] >> 4),
    range: hex(rom[0x7fff] & 0x0f),
    regionSize: hex(rom[0x7fff]),
    countryOk: rom[0x7fff] >> 4 === COUNTRY_GG,
    rangeOk: (rom[0x7fff] & 0x0f) === RANGE_32K,
    /* the sums, printed for a reader checking the cart on hardware */
    sumRange: `0x${sum.range.toString(16).padStart(4, '0')}`,
    sumWhole: `0x${sum.whole.toString(16).padStart(4, '0')}`,
    sumSlots: `0x${sum.slots.toString(16).padStart(4, '0')}`,
    sumSecond: `0x${sum.second.toString(16).padStart(4, '0')}`,
    sumFirst: `0x${sum.first.toString(16).padStart(4, '0')}`,
    sumOk: checksum === sum.range,
  };
}

const onDisk = new Uint8Array(readFileSync(path));
const before = header(onDisk);

if (checkOnly) {
  const problems = [];
  if (before.bytes !== 32768)
    problems.push(`${before.bytes} bytes: the image is not a 32 KiB cartridge`);
  if (before.tmr !== TMR) problems.push(`$7FF0 reads "${before.tmr}", not ${TMR}`);
  if (!before.countryOk)
    problems.push(
      `$7FFF high nibble is ${before.country}, not 0x7: an SMS country code boots the image in SMS compatibility mode - 256x192 timing, 6-bit palette - on hardware this port has never measured`,
    );
  if (!before.rangeOk)
    problems.push(
      `$7FFF low nibble is ${before.range}, not 0xc: that is the checksum range, and 0xc is the 32 KiB image this cart is`,
    );
  if (storeSum) {
    if (!before.sumOk)
      problems.push(
        `$7FFA/$7FFB = ${before.checksum}: the sum over $0000..$7FF0 is ${before.sumRange} (whole image ${before.sumWhole}, slots ${before.sumSlots}, second bank ${before.sumSecond}, first ${before.sumFirst})`,
      );
  } else if (!before.marker)
    problems.push(
      `$7FFA/$7FFB = ${before.checksumLow} ${before.checksumHigh}: a Game Gear cartridge carries $58 $58 there, the "88" in the checksum field that says what the cart is`,
    );
  if (before.reserved !== '0x00 0x00')
    problems.push(`$7FF8/$7FF9 = ${before.reserved}: the reserved pair is left 00 00`);
  if (before.version !== 0)
    problems.push(`$7FFE low nibble is ${before.version}: the version field is 0`);
  console.log(JSON.stringify(before, null, 2));
  for (const p of problems) console.log(`  FAIL  ${p}`);
  if (problems.length) process.exit(1);
  console.log(
    `  ok: ${before.bytes} bytes, ${TMR}, $7FFF ${before.regionSize} (Game Gear International, 32 KiB), ${
      storeSum
        ? `checksum ${before.checksum} = the sum over $0000..$7FF0`
        : 'marker 88 in the checksum field'
    }, product ${before.product} v${before.version}.`,
  );
  process.exit(0);
}

if (before.bytes !== 32768) {
  console.error(
    `${path} is ${before.bytes} bytes: fill the header on the padded image, not a partial link`,
  );
  process.exit(1);
}
/* Every header byte goes down before the sums are computed, so the values printed describe the
   image this tool writes. $7FFF is left exactly as the build wrote it: it is the byte that chooses
   the hardware the cartridge runs on, and this port's measurements are all from the image that byte
   boots. */
onDisk[0x7ff0 + 0] = 0x54; /* T */
onDisk[0x7ff0 + 1] = 0x4d; /* M */
onDisk[0x7ff0 + 2] = 0x52; /* R */
onDisk[0x7ff0 + 3] = 0x20;
onDisk[0x7ff0 + 4] = 0x53; /* S */
onDisk[0x7ff0 + 5] = 0x45; /* E */
onDisk[0x7ff0 + 6] = 0x47; /* G */
onDisk[0x7ff0 + 7] = 0x41; /* A */
onDisk[0x7ff8] = 0x00;
onDisk[0x7ff9] = 0x00;
onDisk[0x7ffc] = PRODUCT[0];
onDisk[0x7ffd] = PRODUCT[1];
onDisk[0x7ffe] = PRODUCT[2];
const sum = sums(onDisk);
onDisk[0x7ffa] = storeSum ? sum.range & 0xff : GG_MARKER;
onDisk[0x7ffb] = storeSum ? (sum.range >> 8) & 0xff : GG_MARKER;
writeFileSync(path, onDisk);

const after = header(new Uint8Array(readFileSync(path)));
console.log(`patched ${path} (${after.bytes} bytes)`);
console.log(
  `  "${after.tmr}"  reserved ${after.reserved}  checksum field ${after.checksumLow} ${after.checksumHigh}` +
    (storeSum ? ' (the sum)' : ' (the "88" a Game Gear cart carries)') +
    `  product ${after.product} v${after.version}`,
);
console.log(
  `  $7FFF ${after.regionSize} (country 0x7 Game Gear International, range 0xc 32 KiB) - left as the build wrote it`,
);
console.log(
  `  sums, not stored: $0000..$7FF0 ${after.sumRange} (the range the nibble names), whole image ${after.sumWhole}, slots ${after.sumSlots}, second bank ${after.sumSecond}, first ${after.sumFirst}`,
);
if (
  !(storeSum ? after.sumOk : after.marker) ||
  after.tmr !== TMR ||
  !after.countryOk ||
  !after.rangeOk ||
  after.reserved !== '0x00 0x00'
) {
  console.log('  FAIL: the patched header does not verify.');
  process.exit(1);
}
console.log('  ok');

function hex(byte) {
  return (byte >>> 0).toString(16);
}
