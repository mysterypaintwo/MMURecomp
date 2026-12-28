#!/usr/bin/env python3
"""Check that the native drawing code gives exactly the original pictures.

    python3 tools/recomp/compare_frames.py                  # a few heavy stages
    python3 tools/recomp/compare_frames.py --stages 1-14,16-38
    python3 tools/recomp/compare_frames.py --baseline old/mmu_recomp

Plays each stage twice with the same button presses and a fixed time step: once
with the translated original drawing code (RECOMP_ORIGINAL_DRAW) and once with
src/fast_draw.cpp. Every frame the game draws is hashed; the two lists must be
equal. --baseline compares two programs instead, both with the native code. A
program can be several words, for example --program "arch -x86_64 build/macos/mmu_recomp".
Each run uses its own temporary copy of the game folder, so saves are safe.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import random
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
PLAYER_FILES = ('savedgame.mmu', 'mmu_port.ini', 'stdout.txt', 'stderr.txt')


def button_script(seconds, variant):
    """Skip the intro, start the stage chosen by RECOMP_STAGE, then walk, jump and shoot."""
    keys = ['6', '8', '10', '12', '14', '16', '18:left', '19:down', '20', '26:right*800']
    pick = random.Random(variant)
    for t in range(27, seconds):
        if variant:  # other timings meet other situations
            keys += [f'{t}.{pick.randrange(5)}:z*{pick.randrange(4, 24)}',
                     f'{t}.{pick.randrange(5, 9)}:Left Shift*{pick.choice((4, 4, 90))}']
            if pick.random() < 0.4:
                keys.append(f'{t}.{pick.randrange(9)}:{pick.choice(("left", "right", "right"))}*{pick.randrange(20, 200)}')
            continue
        keys += [f'{t}:z*18', f'{t}.6:Left Shift*4']
        if t > 40 and t % 3 == 2:
            keys.append(f'{t}.1:{"left" if t % 2 else "right"}*150')
    return ','.join(keys)


def play(program, game, stage, seconds, original, variant=0):
    with tempfile.TemporaryDirectory(prefix='mmu-frames-') as temp:
        folder = Path(temp, 'game')
        folder.mkdir()
        for path in game.iterdir():
            if path.name == 'options.xopts':
                (folder / path.name).write_bytes(path.read_bytes())
            elif path.name not in PLAYER_FILES:
                (folder / path.name).symlink_to(path)
        hashes = Path(temp, 'hashes.txt')
        env = {**os.environ, 'RECOMP_STAGE': str(stage), 'RECOMP_GOD': '1', 'RECOMP_FIXED_STEP': '16.6667',
               'RECOMP_FRAME_HASH': str(hashes), 'RECOMP_FRAME_STATS': '5', 'RECOMP_TRACE_STATES': '1',
               'RECOMP_AUTOPRESS': button_script(seconds, variant), 'RECOMP_QUIT_AFTER': str(seconds)}
        if original:
            env['RECOMP_ORIGINAL_DRAW'] = '1'
        run = subprocess.run([*program, str(folder)], cwd=temp, env=env, text=True, errors='replace',
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        frames = hashes.read_text().splitlines() if hashes.exists() else []
        problem = ''
        if run.returncode != 0 or 'fatal signal' in run.stdout:
            problem = f'stopped with code {run.returncode}'
        elif 'InGame' not in run.stdout:
            problem = 'never reached the stage'
        times = [float(x) for x in re.findall(r'mean ([\d.]+)', run.stdout)]
        return frames, times[-1] if times else 0.0, problem


def command(text):
    """Words of a command, with file names made absolute: the games run in temporary folders."""
    return [os.path.abspath(word) if os.path.isfile(word) else word for word in shlex.split(text)]


def parse_stages(text):
    stages = []
    for part in text.split(','):
        first, _, last = part.partition('-')
        stages += range(int(first), int(last or first) + 1)
    return stages


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--program', default=str(ROOT / 'build' / 'native' / 'mmu_recomp'))
    ap.add_argument('--baseline', help='compare with this program instead of the original drawing code')
    ap.add_argument('--game', type=Path, default=ROOT / 'game')
    ap.add_argument('--stages', type=parse_stages, default=[4, 25, 27], help='default: 4,25,27')
    ap.add_argument('--seconds', type=int, default=60, help='game time per run (default 60)')
    ap.add_argument('--variant', type=int, default=0, help='another number plays with other button presses')
    ap.add_argument('--jobs', type=int, default=max(2, (os.cpu_count() or 4) // 2), help='games at the same time')
    args = ap.parse_args()
    program = command(args.program)
    other = command(args.baseline) if args.baseline else program
    failed = 0
    with ThreadPoolExecutor(args.jobs) as pool:
        runs = [(stage, pool.submit(play, other, args.game.resolve(), stage, args.seconds, not args.baseline, args.variant),
                 pool.submit(play, program, args.game.resolve(), stage, args.seconds, False, args.variant)) for stage in args.stages]
        for stage, before, after in runs:
            (a, time_a, problem_a), (b, time_b, problem_b) = before.result(), after.result()
            different = [i for i, (x, y) in enumerate(zip(a, b)) if x != y]
            result = problem_a or problem_b
            if not result and (different or len(a) != len(b) or not a):
                result = f'DIFFERENT: {len(different)} frames, first {different[:1]}, lengths {len(a)} and {len(b)}'
            failed += bool(result)
            print(f'stage {stage:2}: {len(b)} frames, {time_a:.2f} -> {time_b:.2f} ms per frame, {result or "same"}',
                  flush=True)
    print('All the same.' if not failed else f'{failed} of {len(runs)} stages failed.')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
