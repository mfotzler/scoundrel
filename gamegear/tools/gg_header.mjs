#!/usr/bin/env node
/* Fill the Game Gear cartridge header, and print what it says.

   The build's own header pass (romdev runs a bundled step after the link) writes `TMR SEGA` at
   $7FF0, a region/size byte at $7FFA, a pair at $7FFB/$7FFC, and the region/size byte the Game
   Gear reads at $7FFF, and pads the image to 32 768 bytes. Measured on this build's output, in the
   bytes on disk:

     $7FF0 "TMR SEGA"                        right
     $7FF8/$7FF9 00 00                       right, reserved
     $7FFA 0xb2                              the region nibble is 0xb, not a Game Gear code
     $7FFB/$7FFC 0x4600                      not a sum of the image, under any of the four below
     $7FFD/$7FFE 00 00                       a Game Gear cartridge says "88" ($58) there
     $7FFF 0x7c                              region 7, size C: Game Gear, 32 KiB

   Two of those matter, and the platform's own documentation says so. The byte at **$7FFF** is the
   one the core reads for a Game Gear image - high nibble region, low nibble size - and romdev
   writes the right thing, 0x7C: region 7 is Game Gear and size C is 32 KiB. Leave an SMS region
   nibble there and genesis_plus_gx boots the image in **SMS compatibility mode**: 256x192 timing
   and the 6-bit palette, so the game draws dark and mis-cropped with nothing wrong in the code.
   That is why this tool's first job is to refuse to touch the byte that works, and why the boot is
   re-checked after the patch: a header step that gets $7FFF wrong is a build that silently changes
   the hardware the cartridge runs on.

   The second is the Game Gear's own signature. A 32 KiB Game Gear cartridge carries `$58` - `8` in
   ASCII - at $7FFA and at $7FFD, the "88" that tells a Game Gear BIOS and a region-checking launcher
   what the cart is; $7FFE is the product code, and this port does not have one, so it stays as the
   build leaves it. genesis_plus_gx tolerates the signature's absence - the linked image boots and
   plays, which is why `frame({op:'verify'})` says nothing about a header that does not name its
   console. The check has to be this file. The measured image says $7FFA 0x76 (the build's region and
   size nibbles, not the signature byte) and $7FFD/$7FFE 00 00.

   The checksum is worth the paragraph it costs. The Master System defines it as the 16-bit sum over
   the slots $8000-$BFFF, $C000-$FFFF and $4000-$7FFF, the header's own two bytes counted as zero,
   stored **big-endian**: $7FFB high, $7FFC low. On a 32 KiB image the answer depends on the banking,
   and this core's mapping is measured (the manifest's notes): file $4000..$7FFF maps to $8000..$FFFF,
   so the slots the hardware adds are the second 16 KiB and its mirrors, and the first 16 KiB is not
   in the sum at all. The linked image carries 0x4600, which is none of the sums: the second bank
   once is 0x76af, the first 0xd380, the whole image 0x4a2f. So it is a placeholder, not a checksum.

   This file writes the **whole-image** sum: every byte of the padded 32 KiB, the two checksum bytes
   counted as zero, computed over the header **as this file leaves it**, so the value and the header
   agree by construction and any outside tool using the same definition agrees with it. The slot sums
   are printed beside it - the hardware's definition under the mapping this core measures - for a
   reader checking the cartridge on hardware, who needs to know which of the two they are being
   shown. genesis_plus_gx verifies neither.

     node gamegear/tools/gg_header.mjs              # patch gamegear/scoundrel.gg in place
     node gamegear/tools/gg_header.mjs --check      # verify, write nothing
     node gamegear/tools/gg_header.mjs build/x.gg   # the same, on another image
*/
import { readFileSync, writeFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

const gg = resolve(import.meta.dirname, '..');
/* A ROM path may be given, for checking an image in build/; the default is the cart in the tree. */
const given = process.argv.slice(2).find((a) => !a.startsWith('--'));
const path = given ? resolve(given) : join(gg, 'scoundrel.gg');
const checkOnly = process.argv.includes('--check');

const TMR = 'TMR SEGA';
const GG_SIGNATURE = 0x58; /* '8': the "88" a 32 KiB Game Gear cartridge carries at $7FFA and $7FFD */
const REGION_GG = 0x7; /* $7FFF's high nibble: Game Gear. romdev writes it; a Game Gear image needs it */
const SIZE_32K = 0xc; /* $7FFF's low nibble: 32 KiB. Size 4 = SMS export is what boots the SMS mode */

/** The checksum definitions, over the image's own bytes, the header's checksum pair counted as zero.
 *  `whole` is the one written: every byte of the padded image, no banking assumed. `slots` is the
 *  hardware's - the slots $8000-$BFFF, $C000-$FFFF and $4000-$7FFF, which on a 32 KiB image are the
 *  second 16 KiB and its mirrors, under the mapping genesis_plus_gx is measured to use. `second` and
 *  `first` are the two banks once each, printed because they are the sums a reader is most likely to
 *  meet, and 0x4600 - what the link leaves - is none of the four. */
function checksums(rom) {
  const skip = (i) => i === 0x7ffb || i === 0x7ffc;
  const sum = (from, to, passes = 1) => {
    let t = 0;
    for (let p = 0; p < passes; p++) for (let i = from; i < to; i++) if (!skip(i)) t += rom[i];
    return t & 0xffff;
  };
  return {
    whole: sum(0, rom.length),
    slots: sum(0x4000, 0x8000, 3),
    second: sum(0x4000, 0x8000),
    first: sum(0, 0x4000),
  };
}

/** The header, read back as the fields that matter. */
function header(rom) {
  const sum = checksums(rom);
  const stored = (rom[0x7ffb] << 8) | rom[0x7ffc];
  const byte = (at) => `0x${rom[at].toString(16).padStart(2, '0')}`;
  return {
    bytes: rom.length,
    tmr: String.fromCharCode(...rom.slice(0x7ff0, 0x7ff8)),
    reserved: `${byte(0x7ff8)} ${byte(0x7ff9)}`,
    regionSize: byte(0x7ffa),
    regionNibble: rom[0x7ffa] >> 4,
    sizeNibble: rom[0x7ffa] & 0x0f,
    checksum: `0x${stored.toString(16).padStart(4, '0')}`,
    checksumWhole: `0x${sum.whole.toString(16).padStart(4, '0')}`,
    checksumSlots: `0x${sum.slots.toString(16).padStart(4, '0')}`,
    checksumSecond: `0x${sum.second.toString(16).padStart(4, '0')}`,
    checksumFirst: `0x${sum.first.toString(16).padStart(4, '0')}`,
    checksumOk: stored === sum.whole,
    signature: `$7FFA ${byte(0x7ffa)}  $7FFD ${byte(0x7ffd)}  $7FFE ${byte(0x7ffe)}`,
    signatureOk: rom[0x7ffa] === GG_SIGNATURE && rom[0x7ffd] === GG_SIGNATURE,
    ggRegionSize: byte(0x7fff),
    ggRegionNibble: rom[0x7fff] >> 4,
    ggSizeNibble: rom[0x7fff] & 0x0f,
    ggRegionOk: rom[0x7fff] >> 4 === REGION_GG,
    ggSizeOk: (rom[0x7fff] & 0x0f) === SIZE_32K,
  };
}

const onDisk = new Uint8Array(readFileSync(path));
const before = header(onDisk);

if (checkOnly) {
  const problems = [];
  if (before.bytes !== 32768)
    problems.push(`${before.bytes} bytes: the image is not a 32 KiB cartridge`);
  if (before.tmr !== TMR) problems.push(`$7FF0 reads "${before.tmr}", not ${TMR}`);
  if (!before.ggRegionOk)
    problems.push(
      `$7FFF = ${before.ggRegionSize}: the region nibble is 0x${before.ggRegionNibble.toString(16)}, not 0x${REGION_GG.toString(16)}. A Game Gear image with an SMS region here boots in SMS compatibility mode - 256x192 timing, 6-bit palette`,
    );
  if (!before.ggSizeOk)
    problems.push(
      `$7FFF = ${before.ggRegionSize}: the size nibble is 0x${before.ggSizeNibble.toString(16)}, not 0x${SIZE_32K.toString(16)} (32 KiB)`,
    );
  if (!before.signatureOk)
    problems.push(
      `${before.signature}: a Game Gear cartridge carries $58 ("8") at $7FFA and at $7FFD, the "88" that says what the cart is`,
    );
  if (!before.checksumOk)
    problems.push(
      `$7FFB/$7FFC = ${before.checksum}: the whole-image sum is ${before.checksumWhole} (slots ${before.checksumSlots}, second bank ${before.checksumSecond}, first ${before.checksumFirst})`,
    );
  console.log(JSON.stringify(before, null, 2));
  for (const p of problems) console.log(`  FAIL  ${p}`);
  if (problems.length) process.exit(1);
  console.log(
    `  ok: ${before.bytes} bytes, ${TMR}, $7FFF ${before.ggRegionSize} (Game Gear, 32 KiB), signature 88, checksum ${before.checksum}.`,
  );
  process.exit(0);
}

if (before.bytes !== 32768) {
  console.error(
    `${path} is ${before.bytes} bytes: fill the header on the padded image, not a partial link`,
  );
  process.exit(1);
}
/* Every header byte goes down before the checksum is computed: the sum counts the image with only
   the checksum pair treated as zero, so the header and its checksum agree for any tool that uses
   the same definition. $7FFF is left exactly as the build wrote it: it is the byte that chooses the
   hardware the core emulates, and this port's measurements are all from the image that byte boots. */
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
onDisk[0x7ffa] = GG_SIGNATURE;
onDisk[0x7ffd] = GG_SIGNATURE;
/* $7FFE is the product code: this port has none, so the build's byte stays. */
onDisk[0x7ffb] = 0x00;
onDisk[0x7ffc] = 0x00;
const sum = checksums(onDisk);
/* High byte first: that is the order the hardware reads the pair. */
onDisk[0x7ffb] = (sum.whole >> 8) & 0xff;
onDisk[0x7ffc] = sum.whole & 0xff;
writeFileSync(path, onDisk);

const after = header(new Uint8Array(readFileSync(path)));
console.log(`patched ${path} (${after.bytes} bytes)`);
console.log(`  "${after.tmr}"  reserved ${after.reserved}  ${after.signature}`);
console.log(
  `  $7FFF ${after.ggRegionSize} (region 0x${after.ggRegionNibble.toString(16)} Game Gear, size 0x${after.ggSizeNibble.toString(16)} 32 KiB) - left as the build wrote it`,
);
console.log(
  `  checksum ${after.checksum} (whole image; slots ${after.checksumSlots}, second bank ${after.checksumSecond}, first ${after.checksumFirst})`,
);
if (
  !after.checksumOk ||
  !after.signatureOk ||
  after.tmr !== TMR ||
  !after.ggRegionOk ||
  !after.ggSizeOk
) {
  console.log('  FAIL: the patched header does not verify.');
  process.exit(1);
}
console.log('  ok');
