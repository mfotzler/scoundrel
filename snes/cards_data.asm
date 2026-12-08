; Card art for the Scoundrel SNES port.
;
; assets/cards.pic and assets/cards.pal are written by snes/tools/make_art.py
; in the SNES 4bpp sprite layout (128 bytes per 16x16 tile, tile N at byte
; N*128, sub-tiles in hardware order). Tile numbers are declared in
; assets/art.h so the C side and the tile pool cannot drift apart.
; snes/tools/check_art.py verifies both.
.include "hdr.asm"

.section ".rodata1" superfree

cards_til:
.incbin "assets/cards.pic"
cards_tilend:

cards_pal:
.incbin "assets/cards.pal"
cards_palend:

.ends
