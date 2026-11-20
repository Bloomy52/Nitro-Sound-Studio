"""Runs a test executable with DS_STUDIO_FIXTURE pointing at a freshly written synthetic archive."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

command = sys.argv[1:]
sys.argv = [sys.argv[0], "unused"]  # catalog_test, imported by the fixture, reads the CLI path from argv
import gui_fixture  # noqa: E402

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        fixture = Path(directory) / "fixture.sdat"
        fixture.write_bytes(gui_fixture.build())
        environment = dict(os.environ, DS_STUDIO_FIXTURE=str(fixture), DS_STUDIO_SCRATCH=directory)
        sys.exit(subprocess.run(command, env=environment).returncode)
