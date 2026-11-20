"""A synthetic SDAT with two songs, one effect archive and three streams, for the player and window tests.

Run as `python gui_fixture.py <new.sdat>` to write it; tests import `build()`.
"""

from pathlib import Path
import struct
import sys

_output = None
if __name__ == "__main__":
    _output = sys.argv[1] if len(sys.argv) > 1 else None
    # catalog_test reads the CLI path from argv at import; writing the fixture does not run the CLI.
    sys.argv = [sys.argv[0], "unused"]
from catalog_test import assemble_archive, block, nitro_file, record_section  # noqa: E402

PCM16_FRAMES = 4000
ADPCM_BLOCK = 36
ADPCM_BLOCKS = 3


def strm(wave_type, channels, rate, loop_start, blocks):
    """blocks: one entry per block, each a list with one bytes object per channel (all the same length)."""
    block_len = len(blocks[0][0])
    last_len = len(blocks[-1][0])

    def samples(length):
        return {0: length, 1: length // 2, 2: (length - 4) * 2}[wave_type]

    total = sum(samples(len(b[0])) for b in blocks)
    head = struct.pack("<BBHHHIIIIIIII", wave_type, 1 if loop_start is not None else 0, channels, rate, 0,
                       loop_start or 0, total, 104, len(blocks), block_len, samples(block_len),
                       last_len, samples(last_len)) + bytes(32)
    data = b"".join(b"".join(parts) for parts in blocks)
    return nitro_file(b"STRM", block(b"HEAD", head), block(b"DATA", data))


def ramp(frames, step):
    return b"".join(struct.pack("<h", (i * step) % 20000 - 10000) for i in range(frames))


def build():
    envelope = (60, 127, 127, 127, 127, 64)
    pcm = struct.pack("<HH6B", 0, 0, *envelope)
    square = struct.pack("<HH6B", 3, 0, *envelope)
    drums = bytes([60, 61]) + struct.pack("<H", 3) + pcm + struct.pack("<H", 1) + pcm
    zones = pcm + square + drums
    pointers = b"".join(struct.pack("<BHx", kind, 72 + i * 10) for i, kind in enumerate((1, 2, 16)))
    bank = nitro_file(b"SBNK", block(b"DATA", bytes(32) + struct.pack("<I", 3) + pointers + zones))
    sample = struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 1) + bytes([64, 64, 64, 64])
    swar = nitro_file(b"SWAR", block(b"DATA", bytes(32) + struct.pack("<II", 1, 64) + sample))

    def sseq(commands):
        return nitro_file(b"SSEQ", block(b"DATA", struct.pack("<I", 28) + commands))

    # Song: lead + percussion track, tempo 150, finite.
    song = sseq(bytes([0xe1, 150, 0, 0xfe, 3, 0, 0x93, 1, 23, 0, 0,
                       0x81, 0, 60, 127, 24, 64, 110, 24, 67, 100, 48, 0xff,
                       0x81, 2, 60, 127, 12, 61, 90, 12, 60, 127, 12, 61, 90, 12, 0xff]))
    # Looping song: a root-track loop, so the roll has a loop region.
    looping = sseq(bytes([0xe1, 100, 0, 0x80, 4, 60, 127, 12, 0x94, 5, 0, 0]))
    effect = bytes([0x81, 1, 72, 127, 24, 0xff])
    entries = struct.pack("<iH4B2x", 0, 0, 100, 64, 64, 0)
    ssar = nitro_file(b"SSAR", block(b"DATA", struct.pack("<II", 32 + len(entries), 1) + entries + effect))

    pcm16 = strm(1, 2, 8000, 1000, [[ramp(500, 7), ramp(500, 13)] for _ in range(PCM16_FRAMES // 500)])
    adpcm = strm(2, 1, 11025, None, [[struct.pack("<hHxx", 0, 0)[:4] + bytes([0x77] * (ADPCM_BLOCK - 4))]
                                     for _ in range(ADPCM_BLOCKS)])
    pcm8 = strm(0, 1, 8000, None, [[bytes(range(0, 200, 2))] for _ in range(4)])

    files = [song, looping, bank, swar, ssar, pcm16, adpcm, pcm8]
    info = record_section(b"INFO", [
        [struct.pack("<3H4B2x", 0, 0, 0, 127, 64, 64, 0), struct.pack("<3H4B2x", 1, 0, 0, 127, 64, 64, 0)],
        [struct.pack("<HH", 4, 0)],
        [struct.pack("<6H", 2, 0, 0, 0xFFFF, 0xFFFF, 0xFFFF)],
        [struct.pack("<2H", 3, 0)],
        [], [], [],
        [struct.pack("<2H4B", file_id, 0, 127, 0, 0, 0) for file_id in (5, 6, 7)],
    ])
    return assemble_archive(files, info, b"")


if __name__ == "__main__":
    if not _output:
        raise SystemExit("usage: gui_fixture.py <new.sdat>")
    Path(_output).write_bytes(build())
