"""Synthetic render scenarios for the owner to run with CTest."""

from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import wave

from catalog_test import CLI, assemble_archive, block, nitro_file, record_section


def archive(commands, drum=False, bad_loop=False, sample=None, tone_root=60, adsr=(127, 127, 127, 127),
            volume=127):
    # Three single-zone instruments use PCM, square wave, and noise respectively.
    envelope = (60, *adsr, 64)
    pcm = struct.pack("<HH6B", 0, 0, *envelope)
    square = struct.pack("<HH6B", 3, 0, tone_root, *envelope[1:])
    third = bytes([60, 61]) + struct.pack("<H", 3) + pcm + struct.pack("<H", 1) + pcm if drum else pcm
    zones = pcm + square + third
    pointers = b"".join(struct.pack("<BHx", kind, 72 + i * 10)
                        for i, kind in enumerate((1, 2, 16 if drum else 3)))
    bank = nitro_file(b"SBNK", block(b"DATA", bytes(32) + struct.pack("<I", 3) + pointers + zones))
    # A bad loop starts at the end of the decoded data.
    sample = sample or (struct.pack("<BBHHHI", 0, 1, 8000, 2094, 1, 0) if bad_loop
              else struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 1)) + bytes([64, 64, 64, 64])
    swar = nitro_file(b"SWAR", block(b"DATA", bytes(32) + struct.pack("<II", 1, 64) + sample))
    sequence = nitro_file(b"SSEQ", block(b"DATA", struct.pack("<I", 28) + commands))
    info = record_section(b"INFO", [
        [struct.pack("<3H4B2x", 0, 0, 0, volume, 64, 64, 0)],
        [], [struct.pack("<6H", 1, 0, 0, 0xFFFF, 0xFFFF, 0xFFFF)],
        [struct.pack("<HH", 2, 0)], [], [], [], [],
    ])
    return assemble_archive([sequence, bank, swar], info, b"")


class RenderTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.source = self.directory / "sound-é.sdat"

    def render(self, commands, destination="sound-é.wav"):
        self.source.write_bytes(archive(commands))
        path = self.directory / destination
        result = subprocess.run([
            str(CLI), "render", str(self.source), "0", str(path), "--rate", "8000", "--max-seconds", "1"
        ], capture_output=True, timeout=15)
        return path, result

    def test_deterministic_instruments_and_timing(self):
        # Even the fastest release takes two 5.2 ms driver updates to fall silent, so each render ends
        # one update after its last note.
        cases = [
            ("sample", bytes([60, 127, 48, 0xFF]), 4042),
            ("square", bytes([0x81, 1, 0xE1, 60, 0, 0xD4, 3, 60, 127, 12, 0xFC, 0xFF]), 6043),
            ("noise", bytes([0xFE, 3, 0, 0x93, 1, 11, 0, 0, 0x80, 48, 0xFF,
                             0x81, 2, 60, 127, 48, 0xFF]), 4042),
        ]
        for name, commands, expected_frames in cases:
            with self.subTest(name=name):
                first, result = self.render(commands, name + ".wav")
                self.assertEqual(result.returncode, 0, result.stderr)
                second, result = self.render(commands, name + "-repeat.wav")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(first.read_bytes(), second.read_bytes())
                self.assertEqual(len(first.read_bytes()), 44 + 4 * expected_frames)
                with wave.open(str(first), "rb") as output:
                    self.assertEqual((output.getnchannels(), output.getsampwidth(), output.getframerate()),
                                     (2, 2, 8000))
                    self.assertEqual(output.getnframes(), expected_frames)
                    self.assertTrue(any(output.readframes(expected_frames)))

    def test_sample_encodings_decode_to_the_same_level(self):
        # A constant 0.5 level: PCM8 64, PCM16 0x4000, and ADPCM with zero deltas from predictor 0x4000.
        samples = {
            "pcm8": struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 4) + bytes([64] * 16),
            "pcm16": struct.pack("<BBHHHI", 1, 1, 8000, 2094, 0, 4) + struct.pack("<8h", *[0x4000] * 8),
            "adpcm": struct.pack("<BBHHHI", 2, 1, 8000, 2094, 1, 3) + struct.pack("<HH", 0x4000, 0) + bytes(12),
        }
        renders = {}
        for name, sample in samples.items():
            self.source.write_bytes(archive(bytes([60, 127, 48, 0xFF]), sample=sample))
            path = self.directory / (name + ".wav")
            result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                     "--rate", "8000", "--max-seconds", "1"], capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr)
            with wave.open(str(path), "rb") as output:
                frames = output.readframes(output.getnframes())
            middle = struct.unpack_from("<2h", frames, 4 * 2000)
            self.assertTrue(1900 < middle[0] < 2200, (name, middle))
            renders[name] = frames
        self.assertEqual(renders["pcm8"], renders["pcm16"])
        self.assertEqual(renders["pcm8"], renders["adpcm"])

    def test_tone_zones_use_their_root_key(self):
        renders = []
        for root, key in ((60, 60), (72, 72)):
            self.source.write_bytes(archive(bytes([0x81, 1, key, 127, 48, 0xFF]), tone_root=root))
            path = self.directory / "tone-{}.wav".format(root)
            result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                     "--rate", "8000", "--max-seconds", "1"], capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr)
            renders.append(path.read_bytes())
        self.assertEqual(renders[0], renders[1])

    def test_tied_notes_release_when_their_length_ends(self):
        loop = struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 4) + bytes([64] * 16)
        # Tie on, two legato notes of 12 ticks, then a 48 tick rest before the track ends.
        commands = bytes([0xC8, 1, 60, 127, 12, 62, 127, 12, 0x80, 48, 0xFF])
        self.source.write_bytes(archive(commands, sample=loop))
        path = self.directory / "tie.wav"
        result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                 "--rate", "8000", "--max-seconds", "1"], capture_output=True, timeout=15)
        self.assertEqual(result.returncode, 0, result.stderr)
        with wave.open(str(path), "rb") as output:
            frames = output.readframes(output.getnframes())
        sound = struct.unpack_from("<2h", frames, 4 * 1000)
        silence = struct.unpack_from("<2h", frames, 4 * 4800)
        self.assertNotEqual(sound, (0, 0))
        self.assertEqual(silence, (0, 0))

    def test_adjacent_tied_notes_match_one_long_note(self):
        loop = struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 4) + bytes([64] * 16)
        frames = []
        for name, commands in (("split", bytes([0xD0, 40, 0xC8, 1, 60, 127, 12, 60, 127, 12, 0xFF])),
                               ("whole", bytes([0xD0, 40, 0xC8, 1, 60, 127, 24, 0xFF]))):
            self.source.write_bytes(archive(commands, sample=loop))
            path = self.directory / (name + ".wav")
            result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                     "--rate", "8000", "--max-seconds", "1"], capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr)
            frames.append(path.read_bytes())
        self.assertEqual(frames[0], frames[1])

    def test_vibrato_changes_pitch_and_respects_delay(self):
        ramp = struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 4) + bytes(range(0, 128, 8))
        note = bytes([60, 127, 48, 0xFF])
        cases = {
            "plain": note,
            "vibrato": bytes([0xCA, 127, 0xCB, 40]) + note,
            "delayed": bytes([0xCA, 127, 0xCB, 40, 0xE0, 0x03, 0xE8]) + note,
        }
        renders = {}
        for name, commands in cases.items():
            self.source.write_bytes(archive(commands, sample=ramp))
            path = self.directory / (name + ".wav")
            result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                     "--rate", "8000", "--max-seconds", "1"], capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertNotIn(b"0xca", result.stderr)
            renders[name] = path.read_bytes()
        self.assertNotEqual(renders["plain"], renders["vibrato"])
        self.assertEqual(renders["plain"], renders["delayed"])

    def test_vibrato_depth_matches_the_driver(self):
        def frequency(commands, name):
            frames = self.render_frames(commands, name)
            left = struct.unpack_from("<{}h".format(2 * 8000), frames, 44)[::2]
            # Speed 1 peaks after 128 updates (0.67 s); measure the square's rising edges around it.
            edges = [i for i in range(4800, 5870) if left[i - 1] <= 0 < left[i]]
            return (len(edges) - 1) / (edges[-1] - edges[0])
        note = bytes([0x81, 1, 60, 127, 96, 0xFF])
        plain = frequency(note, "plain.wav")
        # Full depth at range 1 swings 63/64 of a semitone.
        vibrato = frequency(bytes([0xCA, 127, 0xCB, 1]) + note, "vibrato.wav")
        self.assertAlmostEqual(vibrato / plain, 2 ** (63 / 64 / 12), delta=0.006)

    def test_variables_and_conditional_prefix(self):
        loop = struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 4) + bytes([64] * 16)
        prefix = bytes([0xB0, 0, 2, 0, 0xB1, 0, 3, 0])  # var0 = 2, then += 3
        cases = [("equal", 5, True), ("different", 6, False)]
        for name, compared, audible in cases:
            with self.subTest(name=name):
                commands = prefix + bytes([0xB8, 0, compared, 0, 0xA2, 60, 127, 48, 0x80, 48, 0xFF])
                self.source.write_bytes(archive(commands, sample=loop))
                path = self.directory / (name + ".wav")
                result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                         "--rate", "8000", "--max-seconds", "1"],
                                        capture_output=True, timeout=15)
                self.assertEqual(result.returncode, 0, result.stderr)
                with wave.open(str(path), "rb") as output:
                    frames = output.readframes(output.getnframes())
                self.assertEqual(any(frames[:4 * 3000]), audible)

    def render_frames(self, commands, name):
        loop = struct.pack("<BBHHHI", 0, 1, 8000, 2094, 0, 4) + bytes([64] * 16)
        self.source.write_bytes(archive(commands, sample=loop))
        path = self.directory / name
        result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                 "--rate", "8000", "--max-seconds", "2"], capture_output=True, timeout=15)
        self.assertEqual(result.returncode, 0, result.stderr)
        return path.read_bytes()

    def test_levels_are_squared_like_the_driver(self):
        def middle(commands, name):
            frames = self.render_frames(commands, name)
            return struct.unpack_from("<h", frames, 44 + 4 * 2000)[0]
        full = middle(bytes([60, 127, 48, 0xFF]), "full.wav")
        # Half velocity, or half track volume, is a quarter of the amplitude (-12 dB).
        for name, commands in (("velocity", bytes([60, 64, 48, 0xFF])),
                               ("volume", bytes([0xC1, 64, 60, 127, 48, 0xFF]))):
            with self.subTest(name=name):
                self.assertAlmostEqual(middle(commands, name + ".wav") / full, 0.25, delta=0.01)

    def test_tremolo_cannot_unmute_a_zero_volume(self):
        # Volume modulation at depth 127, range 16 swings far past the -72.3 dB floor.
        frames = self.render_frames(bytes([0xC1, 0, 0xCC, 1, 0xCA, 127, 0xCD, 16, 60, 127, 48, 0xFF]),
                                    "muted.wav")
        self.assertFalse(any(frames[44:]))

    def test_release_fades_in_decibels(self):
        # Release 100 loses 295/128 cB per 5.2 ms update: -11 dB after 0.25 s and silent after 1.6 s.
        frames = self.render_frames(bytes([0xD3, 100, 60, 127, 12, 0xFF]), "release.wav")
        def peak(start, count=40):
            return max(abs(v) for v in struct.unpack_from("<{}h".format(2 * count), frames, 44 + 4 * start))
        note_off = 1000
        held = peak(note_off - 100)
        self.assertAlmostEqual(peak(note_off + 2000) / held, 10 ** (-11.1 / 20), delta=0.02)
        self.assertGreater(peak(note_off + 8000), 0)
        self.assertLess((len(frames) - 44) // 4, note_off + 13200)

    def test_prefixes_supply_the_final_parameter(self):
        note = bytes([60, 127, 12, 0xFF])
        fixed = self.render_frames(bytes([0x80, 24]) + note, "fixed.wav")
        # Variable 0 holds 24, then a rest takes its length from it.
        variable = self.render_frames(bytes([0xB0, 0, 24, 0, 0xA1, 0x80, 0]) + note, "variable.wav")
        # A random range with equal bounds is a fixed value.
        ranged = self.render_frames(bytes([0xA0, 0x80, 24, 0, 24, 0]) + note, "ranged.wav")
        # A velocity-style fixed parameter comes before the wrapped duration.
        duration = self.render_frames(bytes([0xB0, 1, 12, 0, 0xA1, 60, 127, 1, 0xFF]), "duration.wav")
        self.assertEqual(fixed, variable)
        self.assertEqual(fixed, ranged)
        self.assertEqual(duration, self.render_frames(bytes([60, 127, 12, 0xFF]), "plain.wav"))

    def test_random_is_seeded_and_bounded(self):
        # var0 = random in [0, 40]; the rest lasts that many ticks before a 12 tick note.
        commands = bytes([0xB6, 0, 40, 0, 0xA1, 0x80, 0, 60, 127, 12, 0xFF])
        first = self.render_frames(commands, "random-a.wav")
        self.assertEqual(first, self.render_frames(commands, "random-b.wav"))
        frames = (len(first) - 44) // 4
        self.assertTrue(12 * 8000 // 96 - 50 <= frames <= 52 * 8000 // 96 + 50, frames)

    def test_unusable_wave_does_not_fail_the_bank(self):
        self.source.write_bytes(archive(bytes([60, 127, 12, 0xFF]), bad_loop=True))
        path = self.directory / "bad.wav"
        result = subprocess.run([str(CLI), "render", str(self.source), "0", str(path),
                                 "--rate", "8000", "--max-seconds", "1"], capture_output=True, timeout=15)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(b"missing or unsupported instruments: 1", result.stderr)

    def test_time_limit_and_existing_output(self):
        commands = bytes([60, 127, 12, 0x94, 0, 0, 0])
        output, result = self.render(commands)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(b"duration limit reached", result.stderr)
        self.assertIn(b"Observed root-track repeat at frames 0 and 1000", result.stderr)
        with wave.open(str(output), "rb") as stream:
            self.assertEqual(stream.getnframes(), 8000)
        data = output.read_bytes()
        sampler = 44 + 4 * 8000
        self.assertEqual(data[sampler:sampler + 4], b"smpl")
        self.assertEqual(struct.unpack_from("<I", data, 4)[0], len(data) - 8)
        self.assertEqual(struct.unpack_from("<II", data, sampler + 52), (0, 999))
        _, result = self.render(commands)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(output.read_bytes(), data)

    def test_reports_errors_without_partial_output(self):
        cases = [
            (bytes([60, 127, 12, 0xA3, 0xFF]), b"unsupported_opcode"),
            (bytes([0x94, 0xFF, 0, 0]), b"malformed_sequence"),
            (bytes([0x94, 0, 0, 0]), b"instruction_limit"),
        ]
        for commands, diagnostic in cases:
            with self.subTest(diagnostic=diagnostic):
                output, result = self.render(commands)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(diagnostic, result.stderr)
                self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
