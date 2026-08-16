"""Minimal LHA writer producing level-0 '-lh0-' (stored) members.

7-Zip can read LZH but not write it, and there is no lha binary here, so this
builds the archive directly. '-lh0-' is uncompressed, which is fine for a
20 KB release and is understood by every LhA/LZX/UnArc on the Amiga.

Level-0 header (path separator is a backslash, as Amiga LhA writes it):
    0   1   header size    (number of bytes from offset 2 to end of header)
    1   1   header checksum (sum of those bytes, mod 256)
    2   5   method id, '-lh0-'
    7   4   compressed size   (LE)
    11  4   original size     (LE)
    15  4   MS-DOS timestamp  (LE: low word = time, high word = date)
    19  1   file attribute
    20  1   header level (0)
    21  1   filename length
    22  n   filename
    22+n 2  CRC-16/ARC of the file data (LE)
The archive is terminated by a single 0x00 byte.
"""

import os
import struct
import time


def crc16(data):
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc & 0xFFFF


def _dos_stamp(epoch):
    t = time.localtime(epoch)
    year = max(1980, t.tm_year)
    date = ((year - 1980) << 9) | (t.tm_mon << 5) | t.tm_mday
    tim = (t.tm_hour << 11) | (t.tm_min << 5) | (t.tm_sec // 2)
    return tim, date


def member(name, data, mtime=None):
    if len(name) > 200:
        raise ValueError("filename too long for a level-0 header: %s" % name)
    tim, date = _dos_stamp(mtime if mtime is not None else time.time())

    h = bytearray(b"-lh0-")
    h += struct.pack("<II", len(data), len(data))
    h += struct.pack("<HH", tim, date)
    h += bytes([0x20, 0x00, len(name)])
    h += name.encode("latin-1")
    h += struct.pack("<H", crc16(data))

    if len(h) > 255:
        raise ValueError("header too large")
    return bytes([len(h), sum(h) & 0xFF]) + bytes(h) + data


def write_archive(out_path, entries):
    """entries: list of (archive_name, source_path)."""
    blob = bytearray()
    for name, src in entries:
        with open(src, "rb") as f:
            data = f.read()
        blob += member(name, data, os.path.getmtime(src))
    blob += b"\0"
    with open(out_path, "wb") as f:
        f.write(bytes(blob))
    return out_path
