; Dungeon wall art for the Scoundrel SNES port.
;
; assets/dungeon.pic is written by snes/tools/make_art.py in the SNES 4bpp
; background layout: 8x8 tiles, 32 bytes each, tile N at byte N*32 - the plain
; reading order, NOT the 16-wide sprite grid the card art lives in. The wall
; shares the font's tile block, so its tile ids are the font's never-printed
; glyphs: a map cell names its tile with eight bits and the font owns all 256 of
; those numbers, so the wall starts at ART_BG_TILE_BASE (128: the first glyph the
; text console cannot print) and ui.c uploads it AFTER the console uploaded the
; font, at ART_BG_TILE_VRAM, overwriting the font's own unprintable glyphs.
; The palette is not here: it is the palette the text prints in, and ui.c
; uploads it from the array in assets/wall.h.
.include "hdr.asm"

.section ".rodata1" superfree

dungeon_til:
.incbin "assets/dungeon.pic"
dungeon_tilend:

.ends
