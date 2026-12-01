#!/usr/bin/env python3
"""Compile, validate and time linked CPU6 loops with a common stack ABI caller."""
import argparse
import csv
import json
from pathlib import Path
import random
import struct
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = ROOT / 'build/out/loop-lab'
BASE, SRC, DST = 0x4000, 0x4101, 0x4807
SIZES = (0, 1, 2, 8, 32, 127, 256, 511)
PILOT = ('sum16', 'copy8', 'find8')
HOLDOUT = ('checksum', 'mismatch', 'signedhits', 'mixedhits', 'copytail', 'volatilecopy',
           'callcopy', 'eqvalue', 'life_evolve')
COPIES = ('copy8', 'copytail', 'volatilecopy', 'callcopy')
OPTIONS = {
    'default': [], 'simple': ['--sdcc-option=--cpu6-simple-allocation'],
    'no-ab': ['--sdcc-option=--cpu6-no-ab-allocation'],
    'no-index': ['--sdcc-option=--cpu6-no-autoindex'],
    'manual': [],
}


def life_cases():
    # Five big-endian words, with bit 0 the leftmost cell of each word.
    src, dst = SRC + 1, DST + 1
    for seed in SIZES:
        board = random.Random(seed).getrandbits(69) & (((1 << 67) - 1) ^ 3)
        next_board = 0
        for cell in range(2, 67):
            neighbors = sum((board >> (cell + d)) & 1 for d in (-2, -1, 1, 2))
            alive = (board >> cell) & 1
            if neighbors == 2 or neighbors == (4 if alive else 3):
                next_board |= 1 << cell
        before = bytearray([0x5a]) * 4096
        struct.pack_into('>3H', before, 0, dst, src, 0)
        for word in range(5):
            struct.pack_into('>H', before, src - BASE + 2 * word, (board >> (16 * word)) & 0xffff)
        after = before.copy()
        for word in range(5):
            struct.pack_into('>H', after, dst - BASE + 2 * word, (next_board >> (16 * word)) & 0xffff)
        yield 69, f'seed-{seed}', None, before + after


def cases(kernel):
    if kernel == 'life_evolve':
        yield from life_cases()
        return
    for n in SIZES:
        initial = bytearray(((i * 193 + (i >> 2) * 17 + 231) & 255) for i in range(4096))
        if kernel == 'find8':
            scenarios = ('absent', 'first', 'middle', 'last')
        elif kernel in COPIES:
            scenarios = ('disjoint', 'forward-overlap', 'backward-overlap', 'same')
        elif kernel == 'eqvalue':
            scenarios = ('equal', 'different')
        elif kernel in ('signedhits', 'mixedhits'):
            scenarios = ('00', '7f', '80', 'ff')
        else:
            scenarios = ('default',)
        for scenario in scenarios:
            mem = initial.copy()
            args = (SRC, n, 0xe7d3)
            result = None
            if kernel in ('sum16', 'checksum'):
                result = 0 if kernel == 'sum16' else args[2]
                for i in range(n):
                    word = struct.unpack_from('>H', mem, SRC - BASE + 2 * i)[0]
                    if kernel == 'sum16':
                        result = (result + word) & 0xffff
                    else:
                        result = ((result << 1 | result >> 15) ^ word) & 0xffff
            elif kernel in COPIES:
                destination = {'disjoint': DST, 'forward-overlap': SRC + 3,
                               'backward-overlap': SRC - 3, 'same': SRC}[scenario]
                args = (destination, SRC, n)
            elif kernel == 'find8':
                key = args[2] & 255
                for i in range(n):
                    if mem[SRC - BASE + i] == key:
                        mem[SRC - BASE + i] ^= 1
                pos = {'absent': None, 'first': 0, 'middle': n // 2, 'last': n - 1}[scenario]
                result = 0
                if n and pos is not None:
                    mem[SRC - BASE + pos] = key
                    result = SRC + pos
            elif kernel in ('mismatch', 'eqvalue'):
                args = (SRC, DST, n)
                for i in range(0, n, 3):
                    mem[DST - BASE + i] = mem[SRC - BASE + i]
                result = sum(mem[DST - BASE + i] != mem[SRC - BASE + i] for i in range(n))
                if kernel == 'eqvalue':
                    result = int(scenario == 'equal')
                    mem[DST - BASE + n] = mem[SRC - BASE + n] ^ (0 if result else 0xff)
            else:
                key = int(scenario, 16)
                args = (SRC, n, 0xa500 | key)
                # Equal low bytes with different promoted values exercise the mixed case.
                for i in range(0, n, 3):
                    mem[SRC - BASE + i] = key
                result = mem[SRC - BASE:SRC - BASE + n].count(key)
                if kernel == 'mixedhits' and key >= 128:
                    result = 0
            struct.pack_into('>3H', mem, 0, *args)
            expected = mem.copy()
            if kernel in COPIES:
                for i in range(n):
                    expected[destination - BASE + i] = expected[SRC - BASE + i]
                if kernel in ('callcopy', 'copytail'):
                    offset = n if kernel == 'copytail' else 0
                    result = (expected[destination - BASE + offset] << 8) | expected[SRC - BASE + offset]
            yield n, scenario, result, mem + expected


def measure(options, variant, kernel):
    directory = OUT / options.tag / variant / kernel
    directory.mkdir(parents=True, exist_ok=True)
    caller = directory / 'caller.s'
    caller.write_text((HERE / 'caller.s.in').read_text().replace('_KERNEL', '_' + kernel))
    if variant == 'manual':
        sources = [HERE / 'manual.s']
    elif kernel == 'life_evolve':
        sources = [ROOT / 'image/programs/life1d/evolve.c']
    elif kernel in PILOT:
        sources = [HERE / 'kernels.c']
    else:
        sources = [HERE / 'holdout.c', HERE / 'twist.c', HERE / 'kernels.c']
    binary, mapping = directory / 'image.bin', directory / 'image.map'
    subprocess.run([options.driver, '-O1', '--lto', '--gc-sections', '--origin', '2000', *OPTIONS[variant],
                    '--map', mapping, '--save-temps', directory / 'ir', caller, *sources, '-o', binary],
                   check=True)
    manifest = json.loads(binary.with_suffix('.bin.build.json').read_text())
    assert manifest['profile'] == 'O1' and manifest['lto'] and manifest['gc'], manifest
    lto = json.loads((directory / 'ir/lto-report.json').read_text())
    if kernel in ('checksum', 'callcopy'):
        callee = '_twist' if kernel == 'checksum' else '_copy8'
        assert any(row['caller'] == '_' + kernel and row['callee'] == callee
                   for row in lto['inlined']), lto
    if kernel == 'volatilecopy' or (options.expect_cpy and variant == 'default' and kernel in COPIES):
        body = (directory / 'ir/unit3.s').read_text().split('_' + kernel + ':\n', 1)[1]
        has_cpy = '\tcpy\n' in body.split('; CPU6 function _' + kernel + ' end', 1)[0]
        assert has_cpy == (kernel != 'volatilecopy'), kernel
    symbols = {name: int(address, 16) for address, _, name in
               (line.split() for line in mapping.read_text().splitlines())}
    entry = symbols['_' + kernel]
    image_bytes = binary.stat().st_size
    # The next exported code address (or segment end) bounds each stand-alone function.
    # A linked runtime helper is outside that interval and still counts in image_bytes.
    code_end = symbols['__code'] + symbols['__code_size']
    addresses = [int(line.split()[0], 16) for line in mapping.read_text().splitlines()
                 if line.split()[1] == 'C']
    function_end = min((address for address in addresses if address > entry), default=code_end)
    assert code_end - symbols['__code'] == manifest['codeBytes'], symbols
    assert manifest['codeBytes'] + manifest['dataBytes'] == image_bytes, manifest
    data = list(cases(kernel))
    child = subprocess.run([options.probe, options.firmware, options.spec, binary,
                            str(symbols['pilot_call']), str(entry), str(symbols['pilot_done'])],
                           input=b''.join(row[3] for row in data), stdout=subprocess.PIPE, check=True)
    lines = child.stdout.decode().splitlines()
    for (n, scenario, expected, _), line in zip(data, lines, strict=True):
        cycles, body, result = map(int, line.split())
        if expected is not None and result != expected:
            raise ValueError(f'{variant} {kernel} n={n} {scenario}: expected {expected}, got {result}')
        yield (options.tag, variant, kernel, scenario, n, cycles, body, function_end - entry, image_bytes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tag', required=True)
    parser.add_argument('--expect-cpy', action='store_true', help='check the experimental copy lowering')
    parser.add_argument('--driver', type=Path, default=ROOT / 'run/cpu6-bare-sdcc')
    parser.add_argument('--firmware', type=Path, default=ROOT / 'build/inputs/firmware.json')
    parser.add_argument('--spec', type=Path, default=ROOT / 'swext/centurion-js/src/firmware-spec.json')
    parser.add_argument('--probe', type=Path, default=OUT / 'native/cpp-loop-probe')
    parser.add_argument('--variants', nargs='+', choices=OPTIONS, default=list(OPTIONS))
    args = parser.parse_args()
    args.driver = args.driver.resolve(strict=True)
    rows = []
    for variant in args.variants:
        for kernel in PILOT + (HOLDOUT if variant == 'default' else ()):
            rows.extend(measure(args, variant, kernel))
    result = OUT / args.tag / 'cycles.csv'
    with result.open('w') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(('compiler', 'variant', 'kernel', 'scenario', 'n', 'call_cycles',
                         'entry_cycles', 'function_bytes', 'image_bytes'))
        writer.writerows(rows)
    print(f'{len(rows)} checked calls: {result}')


if __name__ == '__main__':
    main()
