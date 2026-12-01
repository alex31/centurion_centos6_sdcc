"""Publish a fresh GCC profile after the CENTOS training workload succeeds."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

destination = Path(sys.argv[1])
boot, firmware, spec, image, *finch = sys.argv[2:]
destination.mkdir(parents=True, exist_ok=True)
with TemporaryDirectory(dir=destination) as directory:
    env = {**os.environ, 'CPU6_PROFILE_DIR': directory, 'CENTURION_FINCH_MODE': 'auto'}
    subprocess.run([boot, firmware, spec, image, '--train'], env=env, check=True)
    if finch:
        probe, program = finch
        subprocess.run([probe, firmware, spec, program], env=env, check=True)
    profiles = list(Path(directory).glob('*.gcda'))
    if len(list(Path(directory).glob('cpu6-block-*.gcda'))) != 8:
        sys.exit('Missing GCC profile for a CPU6 microcode block')
    for profile in profiles:
        profile.replace(destination / profile.name)
    (destination / 'ready').touch()
