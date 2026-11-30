"""Publish a fresh GCC profile after the CENTOS training workload succeeds."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

destination = Path(sys.argv[1])
destination.mkdir(parents=True, exist_ok=True)
with TemporaryDirectory(dir=destination) as directory:
    subprocess.run(
        [*sys.argv[2:], '--train'],
        env={**os.environ, 'CPU6_PROFILE_DIR': directory},
        check=True,
    )
    profiles = list(Path(directory).glob('*.gcda'))
    if len(list(Path(directory).glob('cpu6-block-*.gcda'))) != 8:
        sys.exit('Missing GCC profile for a CPU6 microcode block')
    for profile in profiles:
        profile.replace(destination / profile.name)
    (destination / 'ready').touch()
