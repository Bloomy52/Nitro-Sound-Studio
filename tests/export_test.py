"""Structural export scenarios for the owner to run with CTest."""

from pathlib import Path
import math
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


def riff_chunks(data):
    offset = 0
    while offset < len(data):
        tag, size = struct.unpack_from("<4sI", data, offset)
        start = offset + 8
        end = start + size
        assert end <= len(data)
        yield tag, data[start:end]
        offset = end + (size & 1)
    assert offset == len(data)


class ExportTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.source = self.directory / "sequence.sdat"

    def invoke(self, command, commands, name, *options, **fixture):
        self.source.write_bytes(archive(commands, **fixture))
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

    def test_conditional_back_edge_is_traced_to_completion(self):
        # var0 counts up while it is below 3, so the note plays three times before the last one.
        commands = bytes([0xb0, 0, 0, 0, 60, 127, 12, 0xb1, 0, 1, 0, 0xbc, 0, 3, 0,
                          0xa2, 0x94, 4, 0, 0, 62, 127, 12, 0xff])
        events = read_midi(self.invoke("export-midi", commands, "counted.mid"))
        self.assertEqual([(e[1], e[3][0]) for e in events if e[2] & 0xf0 == 0x90],
                         [(0, 60), (12, 60), (24, 60), (36, 62)])
        self.assertFalse(any(s == 0xb0 and v[0] in (116, 117) for _, _, s, v in events))

    def test_shared_command_tail_does_not_cut_off_another_track(self):
        commands = bytes([0xfe, 3, 0, 0x93, 1, 12, 0, 0, 60, 127, 6, 0xff,
                          0x80, 12, 0x94, 8, 0, 0])
        events = read_midi(self.invoke("export-midi", commands, "shared-tail.mid"))
        self.assertEqual([(track, tick) for track, tick, status, _ in events
                          if status & 0xf0 == 0x90], [(1, 0), (2, 12)])
        self.assertIn((2, 18, 0x81, (60, 0)), events)
        self.assertFalse(any(s & 0xf0 == 0xb0 and v[0] in (116, 117) for _, _, s, v in events))

    def test_reopened_track_restores_midi_channel_defaults(self):
        first = bytes([0x81, 1, 0xc0, 0, 0xc1, 80, 0xd5, 32, 0xc4, 64, 0xc5, 12,
                       0xc7, 0, 60, 127, 20, 0xff])
        root = bytes([0xfe, 3, 0, 0x93, 1, 16, 0, 0, 0x80, 12,
                      0x93, 1, 16 + len(first), 0, 0, 0xff])
        events = read_midi(self.invoke("export-midi", root + first + bytes([60, 127, 24, 0xff]),
                                       "reopened.mid"))
        reset = [(status, values) for track, tick, status, values in events
                 if track == 1 and tick == 12]
        self.assertIn((0x80, (60, 0)), reset)
        for event in [(0xc0, (0,)), (0xb0, (7, 127)), (0xb0, (10, 64)), (0xb0, (11, 127)),
                      (0xe0, (0, 64)), (0xb0, (6, 2))]:
            self.assertLess(reset.index(event), reset.index((0x90, (60, 127))))
        self.assertNotIn((1, 20, 0x80, (60, 0)), events)

    def test_disagreeing_tracks_omit_loop_metadata(self):
        # Track 0 repeats every 12 ticks. Track 1 starts alongside it and repeats every 24.
        commands = bytes([0xfe, 3, 0, 0x93, 1, 15, 0, 0, 60, 127, 12, 0x94, 8, 0, 0,
                          61, 127, 24, 0x94, 15, 0, 0])
        events = read_midi(self.invoke("export-midi", commands, "conflict.mid"))
        self.assertFalse(any(s & 0xf0 == 0xb0 and v[0] in (116, 117) for _, _, s, v in events))
        wave = self.invoke("render", commands, "conflict.wav", "--rate", "8000", "--max-seconds", "1")
        riff, = riff_chunks(wave)
        self.assertEqual(riff[0], b"RIFF")
        self.assertNotIn(b"smpl", dict(riff_chunks(riff[1][4:])))

    def test_wav_loop_count_and_embedded_points(self):
        # Four intro ticks, followed by a twelve-tick loop at 96 ticks/second.
        commands = bytes([0x80, 4, 60, 127, 12, 0x94, 2, 0, 0])
        for loops in (1, 2, 3):
            with self.subTest(loops=loops):
                wave = self.invoke("render", commands, f"loops-{loops}.wav",
                                   "--rate", "8000", "--loops", str(loops))
                riff, = riff_chunks(wave)
                chunks = dict(riff_chunks(riff[1][4:]))
                start, end = struct.unpack_from("<II", chunks[b"smpl"], 44)
                self.assertGreater(start, 0)
                self.assertEqual(len(chunks[b"data"]) // 4,
                                 start + (end + 1 - start) * loops)
                self.assertEqual(struct.unpack_from("<I", chunks[b"smpl"], 28)[0], 1)

    def test_wav_loop_count_preserves_finite_ending(self):
        commands = bytes([60, 127, 12, 0xff])
        one = self.invoke("render", commands, "one.wav", "--loops", "1")
        three = self.invoke("render", commands, "three.wav", "--loops", "3")
        self.assertEqual(one, three)

    def test_wav_loop_count_preserves_conditional_exit(self):
        # var0 counts passes; the fifth jumps past the unconditional back edge to the last note.
        commands = bytes([0xb0, 0, 0, 0, 60, 127, 48, 0xb1, 0, 1, 0, 0xb9, 0, 5, 0,
                          0xa2, 0x94, 24, 0, 0, 0x94, 4, 0, 0, 62, 127, 12, 0xff])
        counted = self.invoke("render", commands, "loops.wav", "--rate", "8000", "--loops", "1")
        timed = self.invoke("render", commands, "timed.wav", "--rate", "8000", "--max-seconds", "60")
        self.assertEqual(counted, timed)
        riff, = riff_chunks(counted)
        self.assertNotIn(b"smpl", dict(riff_chunks(riff[1][4:])))
        events = read_midi(self.invoke("export-midi", commands, "exit.mid"))
        self.assertEqual([e[3][0] for e in events if e[2] & 0xf0 == 0x90], [60] * 5 + [62])

    def test_wav_unreachable_conditional_exit_keeps_loop(self):
        # Nothing in the sequence changes var0, so the exit cannot fire and the loop is endless.
        commands = bytes([60, 127, 12, 0xb8, 0, 1, 0, 0xa2, 0xff, 0x94, 0, 0, 0])
        riff, = riff_chunks(self.invoke("render", commands, "waiting.wav", "--rate", "8000"))
        self.assertIn(b"smpl", dict(riff_chunks(riff[1][4:])))

    def test_wav_reports_which_limit_ended_rendering(self):
        commands = bytes([60, 127, 12, 0x94, 0, 0, 0])
        self.source.write_bytes(archive(commands))
        for loops, reason in (("2", b"loop count reached"), ("100", b"duration limit reached")):
            with self.subTest(loops=loops):
                result = subprocess.run(
                    [str(CLI), "render", str(self.source), "0", str(self.directory / f"{loops}.wav"),
                     "--rate", "8000", "--loops", loops, "--max-seconds", "1"],
                    capture_output=True, timeout=15)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn(reason, result.stderr)

    def test_soundfont_links_samples_and_drum_preset(self):
        commands = bytes([0x81, 2, 60, 127, 12, 61, 127, 12, 0xff])
        result = self.invoke("export-sf2", commands, "bank.sf2", drum=True)
        riff, = riff_chunks(result)
        self.assertEqual((riff[0], riff[1][:4]), (b"RIFF", b"sfbk"))
        lists = {}
        for tag, data in riff_chunks(riff[1][4:]):
            self.assertEqual(tag, b"LIST")
            lists[data[:4]] = dict(riff_chunks(data[4:]))

        tables = lists[b"pdta"]
        self.assertEqual(list(tables), [b"phdr", b"pbag", b"pmod", b"pgen", b"inst",
                                       b"ibag", b"imod", b"igen", b"shdr"])
        presets = list(struct.iter_unpack("<20s3H3I", tables[b"phdr"]))
        self.assertEqual([(row[1], row[2], row[3]) for row in presets[:-1]],
                         [(0, 0, 0), (1, 0, 1), (2, 0, 2), (2, 128, 3)])
        self.assertEqual(presets[-1][0][:3], b"EOP")
        preset_gens = list(struct.iter_unpack("<HH", tables[b"pgen"]))
        self.assertEqual(preset_gens, [(41, 0), (41, 1), (41, 2), (41, 2), (0, 0)])

        instruments = list(struct.iter_unpack("<20sH", tables[b"inst"]))
        self.assertEqual([row[1] for row in instruments], [0, 1, 2, 4])
        bags = list(struct.iter_unpack("<HH", tables[b"ibag"]))
        generators = list(struct.iter_unpack("<HH", tables[b"igen"]))
        self.assertEqual([generators[a[0]] for a in bags[2:-1]],
                         [(43, 60 | (60 << 8)), (43, 61 | (61 << 8))])
        self.assertEqual([generators[b[0] - 1] for b in bags[1:]],
                         [(53, 0), (53, 1), (53, 2), (53, 0)])
        samples = list(struct.iter_unpack("<20s5IBbHH", tables[b"shdr"]))
        self.assertEqual(len(samples), 4)
        pcm = lists[b"sdta"][b"smpl"]
        for _, start, end, loop_start, loop_end, _, _, _, _, kind in samples[:-1]:
            self.assertEqual(kind, 1)
            self.assertGreaterEqual(loop_start - start, 8)
            self.assertGreaterEqual(loop_end - loop_start, 32)
            self.assertGreaterEqual(end - loop_end, 8)
            self.assertEqual(pcm[2 * end:2 * (end + 46)], bytes(92))
        # The rate comes from the 2094 channel timer, not the rounded 8000 Hz field.
        self.assertEqual(samples[0][5], round(16756991 / 2094))
        # Drums stay on an ordinary channel, which honours note-offs, with the kit from bank 0.
        midi = read_midi(self.invoke("export-midi", commands, "drums.mid", drum=True))
        self.assertFalse(any(status & 15 == 9 for _, _, status, _ in midi if status < 0xf0))
        self.assertEqual([event[3][0] for event in midi if event[2] == 0x90], [60, 61])
        self.assertEqual([event[3] for event in midi if event[2] == 0xc0][-1], (2,))

    def soundfont_zones(self, data):
        riff, = riff_chunks(data)
        lists = {chunk[:4]: dict(riff_chunks(chunk[4:])) for _, chunk in riff_chunks(riff[1][4:])}
        tables = lists[b"pdta"]
        bags = [row[0] for row in struct.iter_unpack("<HH", tables[b"ibag"])]
        generators = [(op, amount - 65536 if amount >= 32768 else amount)
                      for op, amount in struct.iter_unpack("<HH", tables[b"igen"])]
        return [dict(generators[a:b]) for a, b in zip(bags, bags[1:])]

    def test_soundfont_envelopes_follow_the_driver(self):
        # Attack 127, decay 80, sustain 0 and release 120: an instant attack, then the driver loses
        # 7680 // 46 and 7680 // 6 (1/128 cB) per 5.2 ms update. Players time a 96 dB fade.
        update = 64 * 2728 / 33513982
        timecents = lambda seconds: round(1200 * math.log2(seconds))
        zones = self.soundfont_zones(self.invoke("export-sf2", bytes([0xff]), "envelope.sf2",
                                                 adsr=(127, 80, 0, 120), tone_root=72))
        pcm, tone = zones[0], zones[1]
        self.assertEqual((pcm[34], pcm[37]), (-12000, 960))
        self.assertEqual(pcm[36], timecents(960 * 128 / (7680 // 46) * update))
        self.assertEqual(pcm[38], timecents(960 * 128 / (7680 // 6) * update))
        self.assertEqual(tone[58], 72)

    def test_vibrato_depth_is_the_modulation_wheel(self):
        # Depth 100, then range 2 doubles it past the wheel's one-semitone maximum.
        events = read_midi(self.invoke("export-midi", bytes([0xca, 100, 60, 127, 12, 0xcd, 2, 0xff]),
                                       "vibrato.mid"))
        self.assertEqual([(tick, values[1]) for _, tick, status, values in events
                          if status & 0xf0 == 0xb0 and values[0] == 1], [(0, 100), (12, 127)])
        riff, = riff_chunks(self.invoke("export-sf2", bytes([0xff]), "vibrato.sf2"))
        lists = {chunk[:4]: dict(riff_chunks(chunk[4:])) for _, chunk in riff_chunks(riff[1][4:])}
        modulators = list(struct.iter_unpack("<HHhHH", lists[b"pdta"][b"imod"]))
        self.assertEqual(modulators, [(0x81, 6, 100, 0, 0)] * 3 + [(0, 0, 0, 0, 0)])

    def test_sequence_volume_folds_into_cc7_as_amplitude(self):
        # Players square CC7, so a sequence volume of 64 scales it by sqrt(64 / 127).
        events = read_midi(self.invoke("export-midi", bytes([0xc1, 100, 60, 127, 12, 0xff]), "volume.mid",
                                       volume=64))
        self.assertEqual([values[1] for _, _, status, values in events
                          if status & 0xf0 == 0xb0 and values[0] == 7], [90, 71])


if __name__ == "__main__":
    unittest.main(verbosity=2)
