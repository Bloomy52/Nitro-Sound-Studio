"""Structural export scenarios for the owner to run with CTest."""

from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

from render_test import CLI, archive


def read_midi(data):
    file_id, length, kind, tracks, division = struct.unpack_from(">4sIHHH", data)
    assert (file_id, length, kind, division) == (b"MThd", 6, 1, 48)
    offset = 14
    messages = []
    for track in range(tracks):
        chunk, size = struct.unpack_from(">4sI", data, offset)
        assert chunk == b"MTrk"
        offset += 8
        end = offset + size
        tick = 0

        def read_vlq():
            nonlocal offset
            value = 0
            for _ in range(4):
                byte = data[offset]
                offset += 1
                value = (value << 7) | (byte & 127)
                if byte < 128:
                    return value
            raise ValueError("Invalid MIDI VLQ")

        while offset < end:
            tick += read_vlq()
            status = data[offset]
            offset += 1
            if status == 0xff:
                meta = data[offset]
                offset += 1
                count = read_vlq()
                values = (meta, *data[offset:offset + count])
            elif status == 0xf0:
                count = read_vlq()
                values = tuple(data[offset:offset + count])
            else:
                count = 1 if status & 0xf0 in (0xc0, 0xd0) else 2
                values = tuple(data[offset:offset + count])
            offset += count
            messages.append((track, tick, status, values))
        assert offset == end
    assert offset == len(data)
    return messages


class ExportTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.source = self.directory / "sequence.sdat"

    def invoke(self, command, commands, name, *options):
        self.source.write_bytes(archive(commands))
        output = self.directory / name
        result = subprocess.run([str(CLI), command, str(self.source), "0", str(output), *options],
                                capture_output=True, timeout=15)
        self.assertEqual(result.returncode, 0, result.stderr)
        return output.read_bytes()

    def test_duke_markers_and_tempo(self):
        # Tempo 100 at tick 0, four ticks of intro, then a 12-tick backward loop.
        commands = bytes([0xe1, 100, 0, 0x80, 4, 60, 127, 12, 0x94, 5, 0, 0])
        marked = read_midi(self.invoke("export-midi", commands, "loop.mid"))
        plain = read_midi(self.invoke("export-midi", commands, "plain.mid", "--no-loop-markers"))

        def marker(event):
            return event[2] & 0xf0 == 0xb0 and event[3][0] in (116, 117)

        self.assertEqual([event for event in marked if marker(event)],
                         [(1, 4, 0xb0, (116, 0)), (1, 16, 0xb0, (117, 0))])
        self.assertEqual([event for event in marked if not marker(event)], plain)
        self.assertIn((0, 0, 0xff, (0x51, *bytes.fromhex("0927c0"))), marked)
        self.assertIn((1, 4, 0x90, (60, 127)), marked)
        self.assertIn((1, 16, 0x80, (60, 0)), marked)

    def test_finite_repeat_has_no_loop_markers(self):
        commands = bytes([0xd4, 2, 60, 127, 12, 0xfc, 0xff])
        events = read_midi(self.invoke("export-midi", commands, "finite.mid"))
        self.assertEqual([event[1] for event in events if event[2] == 0x90], [0, 12])
        self.assertFalse(any(s == 0xb0 and v[0] in (116, 117) for _, _, s, v in events))


if __name__ == "__main__":
    unittest.main(verbosity=2)
