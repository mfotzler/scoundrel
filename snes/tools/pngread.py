#!/usr/bin/env python3
"""Read the two file formats the art pipeline produces: 8-bit indexed PNG and .pal.

Pure stdlib (no PIL on the host). The PNG reader handles every scanline filter so
it can also read the SDK's example sheets, which are not filter-0.
"""
import struct
import zlib


def png_chunks(path):
    with open(path, "rb") as fh:
        data = fh.read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit("%s is not a PNG" % path)
    pos = 8
    chunks = []
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos : pos + 4])
        tag = data[pos + 4 : pos + 8]
        chunks.append((tag, data[pos + 8 : pos + 8 + length]))
        pos += 12 + length
        if tag == b"IEND":
            break
    return chunks


def png_sheet(path):
    """(palette, rows of palette indices) for an 8-bit indexed PNG."""
    chunks = png_chunks(path)
    ihdr = [body for tag, body in chunks if tag == b"IHDR"][0]
    w, h = struct.unpack(">II", ihdr[:8])
    if ihdr[8] != 8 or ihdr[9] != 3:
        raise SystemExit("%s is not an 8-bit indexed PNG" % path)
    plte = [body for tag, body in chunks if tag == b"PLTE"][0]
    palette = [(plte[i], plte[i + 1], plte[i + 2]) for i in range(0, len(plte), 3)]
    idat = b"".join(body for tag, body in chunks if tag == b"IDAT")
    raw = zlib.decompress(idat)
    rows = []
    prev = bytearray(w)
    for y in range(h):
        start = y * (w + 1)
        row = unfilter(raw[start], raw[start + 1 : start + 1 + w], prev)
        rows.append(list(row))
        prev = row
    return palette, rows


def unfilter(kind, data, prev):
    """Undo one PNG scanline filter; indexed pixels are one byte wide."""
    out = bytearray(len(data))
    for i, value in enumerate(data):
        left = out[i - 1] if i else 0
        up = prev[i]
        ul = prev[i - 1] if i else 0
        if kind == 0:
            out[i] = value
        elif kind == 1:  # Sub
            out[i] = (value + left) & 0xFF
        elif kind == 2:  # Up
            out[i] = (value + up) & 0xFF
        elif kind == 3:  # Average
            out[i] = (value + (left + up) // 2) & 0xFF
        elif kind == 4:  # Paeth
            p = left + up - ul
            pa, pb, pc = abs(p - left), abs(p - up), abs(p - ul)
            pred = left if (pa <= pb and pa <= pc) else (up if pb <= pc else ul)
            out[i] = (value + pred) & 0xFF
        else:
            raise SystemExit("bad PNG filter %d" % kind)
    return out


def pal_colors(path):
    """The .pal as a list of RGB triples, in the order the PPU uses them."""
    with open(path, "rb") as fh:
        data = fh.read()
    colors = []
    for i in range(0, len(data), 2):
        v = struct.unpack("<H", data[i : i + 2])[0]
        colors.append(((v & 0x1F) << 3, ((v >> 5) & 0x1F) << 3, ((v >> 10) & 0x1F) << 3))
    return colors
