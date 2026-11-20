"""Streams, piano rolls and live playback through the CLI, against the synthetic window fixture."""

import json
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import wave

from catalog_test import CLI
import gui_fixture


class StreamRollTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = Path(directory.name)
        self.source = self.directory / "fixture.sdat"
        self.source.write_bytes(gui_fixture.build())

    def run_cli(self, *arguments, timeout=30):
        return subprocess.run([str(CLI), *map(str, arguments)], capture_output=True, timeout=timeout)

    def roll(self, index, *extra):
        result = self.run_cli("roll", self.source, index, *extra)
        self.assertEqual(result.returncode, 0, result.stderr)
        return json.loads(result.stdout)

    def render_stream(self, index):
        path = self.directory / f"stream{index}.wav"
        result = self.run_cli("render-stream", self.source, index, path)
        self.assertEqual(result.returncode, 0, result.stderr)
        return path

    def test_pcm16_stream_keeps_channels_and_loop(self):
        path = self.render_stream(0)
        with wave.open(str(path)) as audio:
            self.assertEqual((audio.getnchannels(), audio.getframerate(), audio.getnframes()),
                             (2, 8000, gui_fixture.PCM16_FRAMES))
            frames = audio.readframes(4)
        self.assertEqual(struct.unpack("<hh", frames[:4]), (-10000, -10000))
        second = struct.unpack("<hh", frames[4:8])
        self.assertEqual(second, (-10000 + 7, -10000 + 13))
        data = path.read_bytes()
        sampler = data.index(b"smpl")
        # One forward loop from the stream's loop offset to its last frame.
        start, end = struct.unpack_from("<II", data, sampler + 52)
        self.assertEqual((start, end), (1000, gui_fixture.PCM16_FRAMES - 1))

    def test_adpcm_and_pcm8_streams_decode(self):
        with wave.open(str(self.render_stream(1))) as audio:
            self.assertEqual((audio.getnchannels(), audio.getframerate()), (1, 11025))
            self.assertEqual(audio.getnframes(), gui_fixture.ADPCM_BLOCKS * (gui_fixture.ADPCM_BLOCK - 4) * 2)
            samples = struct.unpack(f"<{audio.getnframes()}h", audio.readframes(audio.getnframes()))
        # Nibble 7 from a zero state adds 11 first; the next step is larger, so the ramp rises.
        self.assertEqual(samples[0], 11)
        self.assertTrue(all(b > a for a, b in zip(samples[:6], samples[1:7])))
        with wave.open(str(self.render_stream(2))) as audio:
            self.assertEqual(audio.getnframes(), 400)
            first = struct.unpack("<hh", audio.readframes(2))
        self.assertEqual(first, (0, 512))
        self.assertNotIn(b"smpl", self.directory.joinpath("stream1.wav").read_bytes())

    def test_malformed_stream_and_missing_index_fail(self):
        data = bytearray(self.source.read_bytes())
        offset = data.index(b"STRM")
        data[offset + 24 + 2] = 5  # channel count
        broken = self.directory / "broken.sdat"
        broken.write_bytes(data)
        result = self.run_cli("render-stream", broken, 0, self.directory / "x.wav")
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"channel", result.stderr)
        self.assertFalse((self.directory / "x.wav").exists())
        result = self.run_cli("render-stream", self.source, 9, self.directory / "y.wav")
        self.assertEqual(result.returncode, 1)

    def test_roll_orders_notes_and_marks_drums(self):
        roll = self.roll(0)
        self.assertEqual(roll["state"], "finished")
        self.assertEqual(roll["parts"], 0b11)
        self.assertAlmostEqual(roll["seconds"], 0.8, places=6)
        self.assertEqual((roll["key_low"], roll["key_high"]), (60, 67))
        starts = [note[0] for note in roll["notes"]]
        self.assertEqual(starts, sorted(starts))
        drums = [note for note in roll["notes"] if note[5]]
        self.assertEqual(len(drums), 4)
        self.assertTrue(all(note[3] == 1 for note in drums))
        lead = [note for note in roll["notes"] if note[3] == 0]
        self.assertEqual([note[2] for note in lead], [60, 64, 67])
        # 24 ticks at tempo 150 and 48 ticks per beat.
        self.assertAlmostEqual(lead[0][1] - lead[0][0], 24 * 60 / (150 * 48), places=6)
        self.assertEqual(roll["loop_start"], -1)

    def test_roll_reports_a_loop_and_effects(self):
        roll = self.roll(1)
        self.assertAlmostEqual(roll["loop_start"], 4 * 60 / (100 * 48), places=6)
        self.assertAlmostEqual(roll["loop_end"], 16 * 60 / (100 * 48), places=6)
        effect = self.roll(0, "--effect", 0)
        self.assertEqual(len(effect["notes"]), 1)
        self.assertEqual(effect["notes"][0][2], 72)
        self.assertEqual(self.run_cli("roll", self.source, 7).returncode, 1)
        self.assertEqual(self.run_cli("roll", self.source, 0, "--effect", 5).returncode, 1)

    def test_null_device_playback(self):
        for arguments in ((0,), (1, "--seconds", "1"), (0, "--effect", 0), (0, "--stream", "--repeat", "--seconds", "1")):
            with self.subTest(arguments=arguments):
                result = self.run_cli("play", self.source, *arguments, "--null-device")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn(b"on Null", result.stderr)
        result = self.run_cli("play", self.source, 0, "--null-device")
        self.assertIn(b"Finished", result.stderr)  # a finite song ends by itself
        result = self.run_cli("play", self.source, 8, "--null-device")
        self.assertEqual(result.returncode, 1)

    def test_stream_below_4096_hz_still_plays(self):
        # The half-second ring of a slow stream holds fewer frames than one read chunk.
        data = bytearray(self.source.read_bytes())
        last = data.rindex(b"STRM")  # the 8000 Hz PCM8 stream
        struct.pack_into("<H", data, last + 28, 3000)
        slow = self.directory / "slow.sdat"
        slow.write_bytes(data)
        result = self.run_cli("play", slow, 2, "--stream", "--null-device", timeout=20)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(b"Finished", result.stderr)


if __name__ == "__main__":
    unittest.main()
