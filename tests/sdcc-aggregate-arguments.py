#!/usr/bin/env python3
"""Check both sides of the CPU6 by-value ABI and time complete calls on the microcoded core."""
import argparse
import csv
import json
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]
INPUTS = ROOT / 'tests/aggregate-arguments'
BASE, SOURCE, WIRE = 0x4000, 0x4301, 0x4c00
CASES = ('call_ptr', 'call_local', 'call_edge', 'call_indirect', 'layout', 'callee')
VALUES = ((0, 0x1180), (0x1234, 0xca7d), (0xffff, 0x88ff), (0x701b, 0x8100))


def witness(size):
    # Check the emitted wire representation against an independent assembly callee.
    code = ['.setcpu 6', '.code', '.export _consume', '; CPU6 function _consume begin',
            '_consume:', ' xfr s,b', ' inr b,2', ' lda (b+)', f' sta ({WIRE})']
    for i in range(size):
        code.extend((' ldab (b+)', f' stab ({WIRE + 2 + i})'))
    if size & 1:
        code.append(' inr b')
    code.extend((' ldb (b)', f' stbb ({WIRE + 2 + size})', ' ldb 0xc36a', ' rsr',
                 '; CPU6 function _consume end'))
    return '\n'.join(code) + '\n'


def assembly_input(size, template):
    # Pass the reference packet to a compiled C callee, with a poison padding byte.
    pushes = ['    ldb (0x4004)', '    stb (-s)']
    if size & 1:
        pushes.extend(('    ldbb 0xa5', '    stbb (-s)'))
    for i in reversed(range(size)):
        pushes.extend((f'    ldbb ({SOURCE + i})', '    stbb (-s)'))
    pushes.extend(('    ldb (0x4002)', '    stb (-s)'))
    return template[:template.index('    ldb (0x4004)')] + '\n'.join(pushes) + '\n' + template[template.index('    ldx 0x85e2'):]


def fixture(size, case, prefix, last):
    before = bytearray((i * 37 + (i >> 3) * 29 + (prefix >> 8)) & 255 for i in range(4096))
    struct.pack_into('>3H', before, 0, SOURCE + (size if case == 'call_edge' else 0), prefix, last)
    after = before.copy()
    suffix = last & 255
    offset = SOURCE - BASE + (size if case in ('call_ptr', 'layout') else 0)
    payload = before[offset:offset + size]
    if case == 'layout':
        after[WIRE - BASE:WIRE - BASE + size + 3] = struct.pack('>H', prefix) + payload + bytes([suffix])
        expected = 0xc36a
    elif case == 'call_edge':
        expected = prefix ^ (payload[-1] << 8) ^ suffix
    else:
        payload[0] ^= suffix
        expected = prefix
        for byte in payload:
            expected = ((expected << 1) ^ byte) & 65535
        expected = (expected + suffix) & 65535
    return before + after, expected


def run(args, size, case, lto):
    work = ROOT / 'build/out/aggregates' / args.tag / str(size) / case / ('lto' if lto else 'plain')
    work.mkdir(parents=True, exist_ok=True)
    name = {'layout': 'call_ptr', 'callee': 'consume'}.get(case, case)
    caller = (ROOT / 'tests/loop-pilot/caller.s.in').read_text().replace('_KERNEL', '_' + name)
    sources = []
    if case == 'callee':
        caller = assembly_input(size, caller)
    else:
        sources.append(INPUTS / 'caller.c')
    if case == 'layout':
        (work / 'wire.s').write_text(witness(size))
        sources.append(work / 'wire.s')
    else:
        sources.append(INPUTS / 'callee.c')
    (work / 'entry.s').write_text(caller)
    image = work / 'image.bin'
    # Measure SDCC's size profile directly rather than the SDK's best-of link.
    profile_flags = ['--sdcc-option=--opt-code-size'] if args.profile == 's' else ['-O' + args.profile]
    with (work / 'build.log').open('w') as log:
        subprocess.run([ROOT / 'run/cpu6-bare-sdcc', *profile_flags, '--gc-sections', '--origin', '2000',
                        f'-DPACKET_SIZE={size}', *(['--lto'] if lto else []), '--map', work / 'image.map',
                        '--save-temps', work / 'ir', '-o', image, work / 'entry.s', *sources],
                       stdout=log, stderr=subprocess.STDOUT, check=True)
    manifest = json.loads(image.with_suffix('.bin.build.json').read_text())
    assert manifest['lto'] == lto and manifest['profile'] == 'O' + args.profile
    if args.profile == '1' and lto and case == 'call_edge':
        imports = json.loads((work / 'ir/lto-report.json').read_text())['inlined']
        # A tail call has already removed JSR; all larger stack frames here need a real call.
        if size > 2:
            assert any(row['caller'] == '_call_edge' and row['callee'] == '_edge' for row in imports), imports
    mapping = {name: int(a, 16) for a, _, name in (line.split() for line in (work / 'image.map').read_text().splitlines())}
    fixtures = [fixture(size, case, *pair) for pair in VALUES]
    cmd = [args.probe, args.firmware, args.spec, image, *(str(mapping[key]) for key in ('pilot_call', '_' + name, 'pilot_done'))]
    result = subprocess.run(cmd, input=b''.join(data for data, _ in fixtures), stdout=subprocess.PIPE, check=True)
    for (prefix, suffix), (_, expected), line in zip(VALUES, fixtures, result.stdout.splitlines(), strict=True):
        cycles, entry_cycles, value = map(int, line.split())
        assert value == expected, (size, case, lto, prefix, suffix, value, expected)
        yield (size, case, int(lto), prefix, suffix, cycles, entry_cycles, image.stat().st_size)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tag', default='final')
    parser.add_argument('--profile', choices=('0', '1', 's'), default='1')
    parser.add_argument('--sizes', type=int, nargs='+', default=[1, 2, 3, 12])
    parser.add_argument('--cases', nargs='+', choices=CASES, default=CASES)
    parser.add_argument('--probe', type=Path, default=ROOT / 'build/out/loop-lab/native/cpp-loop-probe')
    parser.add_argument('--firmware', type=Path, default=ROOT / 'build/inputs/firmware.json')
    parser.add_argument('--spec', type=Path, default=ROOT / 'swext/centurion-js/src/firmware-spec.json')
    args = parser.parse_args()
    rows = []
    for size in args.sizes:
        for case in args.cases:
            for lto in (False, True):
                rows.extend(run(args, size, case, lto))
    output = ROOT / 'build/out/aggregates' / args.tag / 'cycles.csv'
    with output.open('w') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(('struct_bytes', 'case', 'lto', 'prefix', 'suffix', 'call_cycles', 'entry_cycles', 'image_bytes'))
        writer.writerows(rows)
    print(f'{len(rows)} checked calls: {output}')


if __name__ == '__main__':
    main()
