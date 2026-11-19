"""Exercise the CLI using synthetic Nitro SDAT archives built from byte layouts."""

import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

CLI = Path(sys.argv.pop(1)).resolve()


def block(tag, payload):
    return struct.pack("<4sI", tag, len(payload) + 8) + payload


def nitro_file(tag, *sections):
    body = b"".join(sections)
    return struct.pack("<4sHHIHH", tag, 0xFEFF, 0x100, 16 + len(body), 16, len(sections)) + body


def record_section(tag, tables):
    section = bytearray(64)
    section[:4] = tag
    for slot, entries in enumerate(tables):
        struct.pack_into("<I", section, 8 + 4 * slot, len(section))
        section += struct.pack("<I", len(entries))
        pointers = len(section)
        section += bytes(4 * len(entries))
        for index, record in enumerate(entries):
            if record is not None:
                struct.pack_into("<I", section, pointers + 4 * index, len(section))
                section += record
        if len(section) % 4 and tag == b"INFO":
            section += bytes(4 - len(section) % 4)
    struct.pack_into("<I", section, 4, len(section))
    return section


def fixture(named=True, partial=False):
    seq = nitro_file(b"SSEQ", block(b"DATA", struct.pack("<I", 28) + b"\xff"))
    bank = nitro_file(b"SBNK", block(b"DATA", bytes(36)))
    wave = nitro_file(b"SWAR", block(b"DATA", bytes(36)))
    stream_header = struct.pack("<4B2H16I", 0, 0, 1, 0, 8000, 0,
                                0, 4, 104, 1, 4, 4, 4, 4, *([0] * 8))
    stream = nitro_file(b"STRM", block(b"HEAD", stream_header), block(b"DATA", bytes(4)))

    def seq_info(file_id, bank_id):
        return struct.pack("<3H4B2x", file_id, 0, bank_id, 127, 64, 64, 0)

    bank_info = struct.pack("<6H", 3, 0, 2, 0, 0xFFFF, 8 if partial else 1)
    info_tables = [
        [seq_info(4, 1), seq_info(1, 9 if partial else 1)] if named else [None, seq_info(1, 1)],
        [],
        [None, bank_info],
        [struct.pack("<2H", file_id, 0) for file_id in (5, 0, 6)],
        [bytes(8)] if partial else [],
        [],
        [],
        [struct.pack("<2H4B", 2, 0, 127, 0, 0, 0)],
    ]
    info = record_section(b"INFO", info_tables)
    symbols = b""
    if named:
        sequence_names = [None] if partial else [b'Lead "A"\\\x01\xe9\0', b"Lead B\0"]
        symbols = record_section(b"SYMB", [
            sequence_names, [], [None, b"Shared\0"], [b"Low\0", b"Mid\0", b"High\0"],
            [], [], [], [b"Stream\0"]
        ])

    return assemble_archive([wave, seq, stream, bank, seq, wave, wave], info, symbols)


def assemble_archive(files, info, symbols):
    fat_size = 12 + 16 * len(files)
    file_start = 64 + len(symbols) + len(info) + fat_size
    fat_entries = bytearray()
    file_body = bytearray(struct.pack("<I20x", len(files)))
    for payload in files:
        offset = file_start + 8 + len(file_body)
        fat_entries += struct.pack("<II8x", offset, len(payload))
        file_body += payload

    sections = [symbols, info, block(b"FAT ", struct.pack("<I", len(files)) + fat_entries),
                block(b"FILE", file_body)]
    header = bytearray(struct.pack("<4sHHIHH", b"SDAT", 0xFEFF, 0x100,
                                   64 + sum(map(len, sections)), 64, 4 if symbols else 3))
    offset = 64
    for section in sections:
        header += struct.pack("<II", offset if section else 0, len(section))
        offset += len(section)
    return header + bytes(64 - len(header)) + b"".join(sections)


def nested_fixture(named=True):
    def sfx(offset, bank, volume):
        return struct.pack("<iH4B2x", offset, bank, volume, 7, 8, 2)

    events = b"\xff\xff"
    entries = sfx(1, 0, 90) + sfx(-1, 0xFFFF, 0) + sfx(0, 0, 100) + sfx(1, 0, 110)
    ssar = nitro_file(b"SSAR", block(b"DATA", struct.pack("<II", 32 + len(entries), 4)
                                     + entries + events))
    first_wave = struct.pack("<BBHHHI", 0, 0, 8000, 2094, 0, 1) + b"\x01\x02\x03\x04"
    second_wave = struct.pack("<BBHHHI", 1, 1, 16000, 1047, 1, 2) + bytes(12)
    swar = nitro_file(b"SWAR", block(b"DATA", bytes(32)
                      + struct.pack("<III", 2, 68, 68 + len(first_wave))
                      + first_wave + second_wave))
    sbnk = nitro_file(b"SBNK", block(b"DATA", bytes(36)))
    info = record_section(b"INFO", [
        [],
        [None, struct.pack("<HH", 2, 0)],
        [struct.pack("<6H", 1, 0, 1, 0xFFFF, 0xFFFF, 0xFFFF)],
        [None, struct.pack("<HH", 0, 0)],
        [None, None, struct.pack("<HHI", 4, 0x8001, 256)],
        [struct.pack("<IBHxIBHxI", 2, 3, 8, 1, 1, 6, 0)],
        [bytes([2, 5, 3])],
        [],
    ])
    symbols = b""
    if named:
        # SSAR symbol rows are pairs of offsets. A separate list names its entries.
        symbols = record_section(b"SYMB", [
            [], [], [b"FX bank\0"], [None, b"FX waves\0"], [None, None, b"SFX player\0"],
            [b"FX group\0"], [b"Stream channels\0"], [],
        ])
        table_offset = len(symbols)
        list_offset = table_offset + 20
        archive_name_offset = list_offset + 12
        symbols += struct.pack("<IIIII", 2, 0, 0, archive_name_offset, list_offset)
        symbols += struct.pack("<III", 2, archive_name_offset + 8, 0)
        symbols += b"Effects\0Hit\0"
        struct.pack_into("<I", symbols, 12, table_offset)
        struct.pack_into("<I", symbols, 4, len(symbols))
    return assemble_archive([swar, sbnk, ssar], info, symbols)


def compare_with_ndspy(path, catalog):
    from ndspy.soundArchive import SDAT

    archive = SDAT.fromFile(str(path))
    rows = []
    def sequence_fields(name, sequence):
        offset = sequence.firstEventOffset
        return (name, offset if offset != -1 else None,
                sequence.bankID if sequence.bankID != 0xFFFF else None, sequence.volume,
                sequence.channelPressure, sequence.polyphonicPressure, sequence.playerID)

    for kind, assets in (("SSEQ", archive.sequences), ("SBNK", archive.banks),
                         ("SWAR", archive.waveArchives), ("STRM", archive.streams),
                         ("SSAR", archive.sequenceArchives)):
        for index, (name, asset) in enumerate(assets):
            if asset is None:
                continue
            row = (kind, index, asset.dataMergeOptimizationID, name)
            if kind == "SSEQ":
                row += (asset.bankID if asset.bankID != 0xFFFF else None, asset.playerID)
            elif kind == "STRM":
                row += (asset.playerID,)
            elif kind == "SBNK":
                # ndspy omits trailing unused slots. The catalog keeps all four.
                slots = asset.waveArchiveIDs
                row += (slots + [None] * (4 - len(slots)),)
            elif kind == "SSAR":
                row += (len(asset.eventsData), [sequence_fields(*pair) for pair in asset.sequences])
            elif kind == "SWAR":
                row += ([(int(w.waveType), w.isLooped, w.sampleRate, w.time, w.loopOffset,
                          w.totalLength - w.loopOffset) for w in asset.waves],)
            rows.append(row)

    actual = []
    for asset in catalog["assets"]:
        row = tuple(asset[key] for key in ("kind", "index", "file_id", "source_name"))
        if asset["kind"] == "SSEQ":
            row += (asset["bank_id"], asset["player_id"])
        elif asset["kind"] == "STRM":
            row += (asset["player_id"],)
        elif asset["kind"] == "SBNK":
            row += (asset["wave_archive_ids"],)
        elif asset["kind"] == "SSAR":
            keys = ("source_name", "event_offset", "bank_id", "volume", "channel_priority",
                    "player_priority", "player_id")
            row += (asset["event_data_length"], [tuple(child[key] for key in keys) for child in asset["sequences"]])
        elif asset["kind"] == "SWAR":
            keys = ("encoding", "loop", "sample_rate", "timer", "loop_start_words", "non_loop_length_words")
            row += ([tuple(wave[key] for key in keys) for wave in asset["waves"]],)
        actual.append(row)
    if actual != rows:
        raise AssertionError(f"Catalog does not match ndspy for {path.name}")

    expected_metadata = []
    for kind, records in (("PLAYER", archive.sequencePlayers), ("GROUP", archive.groups),
                          ("STREAM_PLAYER", archive.streamPlayers)):
        for index, (name, value) in enumerate(records):
            if value is None:
                continue
            row = {"kind": kind, "index": index, "source_name": name,
                   "display_name": name or f"{kind}_{index:04}"}
            if kind == "PLAYER":
                row.update(max_sequences=value.maxSequences, heap_size=value.heapSize,
                           channel_mask=sum(1 << channel for channel in value.channels))
            elif kind == "GROUP":
                row["members"] = [dict(zip(("type", "options", "id"), member.save())) for member in value]
            else:
                row["channels"] = value.channels
            expected_metadata.append(row)
    if catalog["metadata"] != expected_metadata:
        raise AssertionError(f"INFO metadata does not match ndspy for {path.name}")


class CatalogTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / "catalog-é.sdat"

    def invoke(self, path=None):
        return subprocess.run([str(CLI), "inspect", str(path or self.path), "--json"],
                              capture_output=True, timeout=15)

    def read_catalog(self, data):
        self.path.write_bytes(data)
        result = self.invoke()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, self.invoke().stdout)
        self.assertEqual(self.path.read_bytes(), data)
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])
        catalog = json.loads(result.stdout)
        self.assertEqual(catalog["schema_version"], 1)
        return catalog

    def test_named(self):
        data = fixture()
        catalog = self.read_catalog(data)
        assets = catalog["assets"]
        self.assertEqual([(a["kind"], a["index"], a["file_id"]) for a in assets], [
            ("SSEQ", 0, 4), ("SSEQ", 1, 1), ("SBNK", 1, 3), ("SWAR", 0, 5),
            ("SWAR", 1, 0), ("SWAR", 2, 6), ("STRM", 0, 2)
        ])
        names = ['Lead "A"\\\x01é', "Lead B", "Shared", "Low", "Mid", "High", "Stream"]
        self.assertEqual([a["source_name"] for a in assets], names)
        self.assertEqual([a["display_name"] for a in assets], names)
        self.assertEqual([a["bank_id"] for a in assets[:2]], [1, 1])
        self.assertEqual(assets[2]["wave_archive_ids"], [2, 0, None, 1])
        fat = struct.unpack_from("<I", data, 32)[0]
        for item in assets:
            start, size = struct.unpack_from("<II", data, fat + 12 + 16 * item["file_id"])
            self.assertEqual((item["file_offset"], item["file_length"]), (start, size))
            self.assertEqual(data[start:start + 4], item["kind"].encode("ascii"))
        self.assertEqual(catalog["diagnostics"], [])
        if os.getenv("DS_STUDIO_COMPARE_NDSPY"):
            compare_with_ndspy(self.path, catalog)

    def test_unnamed_sparse(self):
        catalog = self.read_catalog(fixture(named=False))
        assets = catalog["assets"]
        self.assertEqual([a["display_name"] for a in assets], [
            "SSEQ_0001", "SBNK_0001", "SWAR_0000", "SWAR_0001", "SWAR_0002", "STRM_0000"
        ])
        self.assertTrue(all(a["source_name"] is None for a in assets))
        self.assertEqual(assets[0]["bank_id"], 1)
        self.assertEqual(assets[1]["wave_archive_ids"], [2, 0, None, 1])
        self.assertEqual(catalog["diagnostics"], [])
        if os.getenv("DS_STUDIO_COMPARE_NDSPY"):
            compare_with_ndspy(self.path, catalog)

    def test_partial_symbols_and_links(self):
        catalog = self.read_catalog(fixture(partial=True))
        first, second = catalog["assets"][:2]
        self.assertEqual([first["display_name"], second["display_name"]], ["SSEQ_0000", "SSEQ_0001"])
        self.assertIsNone(first["source_name"])
        self.assertIsNone(second["source_name"])
        self.assertEqual(second["bank_id"], 9)
        self.assertEqual(catalog["assets"][2]["wave_archive_ids"], [2, 0, None, 8])
        self.assertEqual(catalog["diagnostics"], [
            {"code": "dangling_bank", "table": "SSEQ", "index": 1, "reference": 9},
            {"code": "dangling_wave_archive", "table": "SBNK", "index": 1, "slot": 3, "reference": 8},
        ])
        self.assertEqual(catalog["metadata"], [
            {"kind": "PLAYER", "index": 0, "source_name": None, "display_name": "PLAYER_0000",
             "max_sequences": 0, "channel_mask": 0, "heap_size": 0}
        ])

    def test_nested_layout(self):
        for named in (True, False):
            with self.subTest(named=named):
                data = nested_fixture(named)
                catalog = self.read_catalog(data)
                bank, swar, ssar = catalog["assets"]
                self.assertEqual(bank["wave_archive_ids"], [1, None, None, None])
                self.assertEqual((swar["kind"], swar["index"], swar["file_id"]), ("SWAR", 1, 0))
                self.assertEqual((ssar["kind"], ssar["index"], ssar["file_id"]), ("SSAR", 1, 2))
                self.assertEqual(ssar["display_name"], "Effects" if named else "SSAR_0001")
                self.assertEqual(ssar["event_data_length"], 2)
                self.assertEqual(ssar["event_data_offset"], ssar["file_offset"] + 80)
                self.assertEqual([s["event_offset"] for s in ssar["sequences"]], [1, None, 0, 1])
                self.assertEqual([s["bank_id"] for s in ssar["sequences"]], [0, None, 0, 0])
                self.assertEqual([s["display_name"] for s in ssar["sequences"]],
                                 ["Hit" if named else "SFX_0000", "SFX_0001", "SFX_0002", "SFX_0003"])
                self.assertEqual([(w["index"], w["display_name"], w["file_offset"] - swar["file_offset"],
                                   w["file_length"], w["loop"]) for w in swar["waves"]],
                                 [(0, "SWAV_0000", 68, 16, False), (1, "SWAV_0001", 84, 24, True)])
                player, group, streamer = catalog["metadata"]
                self.assertEqual((player["index"], player["max_sequences"], player["channel_mask"],
                                  player["heap_size"]), (2, 4, 0x8001, 256))
                self.assertEqual(group["members"], [
                    {"type": 3, "options": 8, "id": 1}, {"type": 1, "options": 6, "id": 0}
                ])
                self.assertEqual(streamer["channels"], [5, 3])
                self.assertEqual(catalog["diagnostics"], [])
                if os.getenv("DS_STUDIO_COMPARE_NDSPY"):
                    compare_with_ndspy(self.path, catalog)

    def test_nested_diagnostics_and_bounds(self):
        data = nested_fixture()
        info, _, fat = struct.unpack_from("<III", data, 24)
        swar = struct.unpack_from("<I", data, fat + 12)[0]
        ssar = struct.unpack_from("<I", data, fat + 44)[0]
        group_table = info + struct.unpack_from("<I", data, info + 28)[0]
        group = info + struct.unpack_from("<I", data, group_table + 4)[0]
        stream_table = info + struct.unpack_from("<I", data, info + 32)[0]
        stream_player = info + struct.unpack_from("<I", data, stream_table + 4)[0]
        symb, symb_size = struct.unpack_from("<II", data, 16)
        ssar_symbols = symb + struct.unpack_from("<I", data, symb + 12)[0]
        cases = [
            (ssar + 28, 0xFFFFFFFF, "invalid_payload"),
            (ssar + 32, 2, "invalid_payload"),
            (ssar_symbols + 16, symb_size, "invalid_table"),
            (swar + 60, 64, "invalid_payload"),
            (swar + 64, 0xFFFFFFFF, "invalid_payload"),
            (swar + 76, 0xFFFFFFFF, "invalid_payload"),
            (group, 3, "invalid_record"),
            (stream_player, 17, "invalid_record"),
        ]
        for offset, value, code in cases:
            with self.subTest(offset=offset):
                broken = bytearray(data)
                struct.pack_into("<I", broken, offset, value)
                self.path.write_bytes(broken)
                self.assert_error(code)

        modified = bytearray(data)
        modified[swar + 68] = 99
        modified[group + 4] = 240
        struct.pack_into("<H", modified, ssar + 36, 2)
        catalog = self.read_catalog(modified)
        self.assertEqual(catalog["diagnostics"], [
            {"code": "unknown_wave_encoding", "table": "SWAR", "index": 1, "slot": 0, "reference": 99},
            {"code": "unknown_group_member_type", "table": "GROUP", "index": 0, "slot": 0, "reference": 240},
            {"code": "dangling_bank", "table": "SSAR", "index": 1, "slot": 0, "reference": 2},
        ])

    def test_malformed(self):
        data = fixture()
        symb, symb_size, info, info_size, fat, _, file, file_size = struct.unpack_from("<8I", data, 16)
        table = info + struct.unpack_from("<I", data, info + 8)[0]
        record = info + struct.unpack_from("<I", data, table + 4)[0]
        names = symb + struct.unpack_from("<I", data, symb + 8)[0]

        cases = [
            ("missing INFO", 24, "<II", (0, 0), "invalid_section"),
            ("missing FAT", 32, "<II", (0, 0), "invalid_section"),
            ("short FILE block", 44, "<I", (4,), "invalid_section"),
            ("section past archive", 40, "<I", (len(data),), "invalid_section"),
            ("bad INFO table pointer", info + 8, "<I", (info_size,), "invalid_table"),
            ("inflated INFO count", table, "<I", (0xFFFFFFFF,), "invalid_table"),
            ("inflated FAT count", fat + 8, "<I", (0xFFFFFFFF,), "invalid_fat"),
            ("truncated INFO record", table + 4, "<I", (info_size - 2,), "invalid_record"),
            ("bad FAT id", record, "<H", (1000,), "invalid_fat"),
            ("FAT begins before payload", fat + 12, "<I", (file + 4,), "invalid_fat"),
            ("FAT crosses FILE end", fat + 12, "<II", (file + file_size - 1, 2), "invalid_fat"),
            ("symbol outside SYMB", names + 4, "<I", (symb_size,), "invalid_symbol"),
            ("unterminated symbol", names + 4, "<I", (symb_size - 1,), "invalid_symbol"),
        ]
        for label, offset, fmt, values, error in cases:
            with self.subTest(label=label):
                broken = bytearray(data)
                struct.pack_into(fmt, broken, offset, *values)
                if label == "unterminated symbol":
                    broken[symb + symb_size - 1] = ord("A")
                self.path.write_bytes(broken)
                self.assert_error(error)
        self.path.write_bytes(data[:12])
        self.assert_error("invalid_header")

    def test_missing_input(self):
        self.assert_error("io_error")

    def test_usage(self):
        result = subprocess.run([str(CLI), "inspect"], capture_output=True, timeout=15)
        self.assertEqual(result.returncode, 2)
        self.assertEqual(result.stdout, b"")
        self.assertIn(b"Usage:", result.stderr)

    def test_external_archive(self):
        source = os.getenv("DS_STUDIO_TEST_SDAT")
        if not source:
            self.skipTest("No optional local SDAT supplied")
        path = Path(source)
        before = hashlib.sha256(path.read_bytes()).digest()
        result = self.invoke(path)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, self.invoke(path).stdout)
        self.assertEqual(hashlib.sha256(path.read_bytes()).digest(), before)
        compare_with_ndspy(path, json.loads(result.stdout))

    def assert_error(self, code):
        result = self.invoke()
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertEqual(result.stdout, b"")
        self.assertTrue(result.stderr.startswith(code.encode() + b":"), result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
