"""Measure the published, serial, inline-lookahead and two-core Finch engines on Linux."""
import argparse
import csv
import math
import os
from pathlib import Path
import re
import resource
import subprocess
import time


def physical_core(cpu):
    directory = Path(f'/sys/devices/system/cpu/cpu{cpu}/topology')
    return tuple((directory / name).read_text().strip() for name in ('physical_package_id', 'core_id'))


def child_seconds():
    usage = resource.getrusage(resource.RUSAGE_CHILDREN)
    return usage.ru_utime + usage.ru_stime


def pin_worker(process, cpu):
    # The worker inherits the main CPU before the first guest instruction.
    deadline = time.monotonic() + 10
    while process.poll() is None and time.monotonic() < deadline:
        threads = {int(p.name) for p in Path(f'/proc/{process.pid}/task').iterdir()} - {process.pid}
        if threads:
            worker, = threads
            os.sched_setaffinity(worker, {cpu})
            assert os.sched_getaffinity(worker) == {cpu}
            return
        time.sleep(0.0005)
    raise RuntimeError('Finch worker did not start')


def invoke(args, mode, command, batched=False):
    # Match the spindle clock of the pre-worker baseline for identical guest workloads.
    env = dict(os.environ, CENTURION_FINCH_MODE=mode, CENTURION_FINCH_CLOCK='legacy',
               CENTURION_FINCH_STATS='1', CENTURION_BENCH_TIMING='1')
    if args.adaptive:
        # Compare the defaults of the installed revisions under normal OS scheduling.
        env.pop('CENTURION_FINCH_MODE')
        env.pop('CENTURION_FINCH_CLOCK')
    else:
        command = ['taskset', '-c', str(args.cpu), *command]
    if batched:
        env['CENTURION_BENCH_FINCH_SLICES'] = '1'
    else:
        env.pop('CENTURION_BENCH_FINCH_SLICES', None)
    start, before = time.perf_counter(), child_seconds()
    with subprocess.Popen(command, env=env, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
        try:
            if mode == 'dual':
                pin_worker(process, args.worker_cpu)
            output, error = process.communicate(timeout=150)
        except BaseException:
            process.kill()
            raise
        if process.returncode:
            raise RuntimeError(error + output[-300:])
    wall = time.perf_counter() - start
    counts = re.search(r'Finch clocks (\d+), windows (\d+), committed (\d+), replayed (\d+)', error)
    if mode in ('dual', 'inline') and not counts:
        raise RuntimeError('Missing Finch window counters')
    return output + error, (wall, child_seconds() - before, *(counts.groups() if counts else ('',) * 4))


def check_apps(output, primes):
    jobs = re.findall(r'^@@BEGIN ([^\n]+)\n(.*?)\n@@END (\d+) ([\d.]+)$', output, re.M | re.S)
    sieve, regressions = jobs
    first = sieve[1].index('2,3,5,7,')
    last = sieve[1].index('Count:', first)
    assert [int(n) for n in re.sub(r'\s', '', sieve[1][first:last]).split(',')] == primes
    assert len(re.findall(r'\bPASS\b', regressions[1])) == 44
    assert not re.search(r'FAIL|ABORT\s+\d|JX\s*\d', regressions[1])
    assert [int(sieve[2]), int(regressions[2])] == [47_800_000, 93_200_000]
    return jobs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', required=True, type=Path, help='published core built with the same probes')
    parser.add_argument('--finch-program', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--rounds', type=int, default=8)
    parser.add_argument('--adaptive', action='store_true',
                        help='compare the two default engines at 3600 RPM without CPU pinning')
    parser.add_argument('--cpu', type=int, default=2)
    parser.add_argument('--worker-cpu', type=int, default=4)
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error('choose at least one repetition')
    if not args.adaptive and not {args.cpu, args.worker_cpu} <= os.sched_getaffinity(0):
        parser.error('both logical CPUs must be accessible')
    if not args.adaptive and physical_core(args.cpu) == physical_core(args.worker_cpu):
        parser.error('choose two different physical cores')

    root = Path(__file__).resolve().parents[1]
    firmware = [root / 'build/inputs/firmware.json', root / 'swext/centurion-js/src/firmware-spec.json']
    image = root / 'build/out/image/centos-apps.img'
    primes = [n for n in range(2, 10001) if all(n % i for i in range(2, math.isqrt(n) + 1))]
    modes = ('published', 'serial', 'inline', 'dual')
    orders = ((0, 1, 3, 2), (1, 2, 0, 3), (2, 3, 1, 0), (3, 0, 2, 1))
    if args.adaptive:
        modes = ('published', 'auto')
        orders = ((0, 1), (1, 0))

    with args.out.open('w', newline='') as stream:
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(('round', 'mode', 'load', 'microsteps', 'seconds', 'invocation_wall', 'invocation_cpu',
                         'total_clocks', 'windows', 'committed_clocks', 'replayed_clocks'))
        for i in range(args.rounds):
            row = i % (2 * len(orders))
            order = orders[row] if row < len(orders) else orders[-1 - row % len(orders)][::-1]
            for index in order:
                mode = modes[index]
                directory = args.baseline if mode == 'published' else root / 'build/out/emulator-cpp'
                output, metrics = invoke(args, mode, [directory / 'cpp-hawk-boot', *firmware, image, '--apps'])
                for label, job in zip(('XSIEVE', 'RUNTESTS'), check_apps(output, primes), strict=True):
                    writer.writerow((i + 1, mode, label, job[2], job[3], *metrics))
                for batched in (False, True):
                    output, metrics = invoke(args, mode, [directory / 'cpp-finch-probe', *firmware,
                                                          args.finch_program], batched)
                    clocks = int(re.search(r'unchanged neighboring data. Microsteps (\d+)', output)[1])
                    assert clocks == (4_831_666 if args.adaptive else 5_237_569)
                    seconds = float(re.search(r'FINCH_SECONDS ([.\d]+)', output)[1])
                    label = 'Finch I/O (slices)' if batched else 'Finch I/O (step)'
                    writer.writerow((i + 1, mode, label, clocks, seconds, *metrics))
                stream.flush()


if __name__ == '__main__':
    main()
