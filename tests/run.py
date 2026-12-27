"""python -I tests/run.py [folder]     must end with ALL OK

Builds the tests (Visual C++) and runs them. With a folder: runs those in it, such as build/linux/x86_64/tests on a Linux machine.
"""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
FOLDER = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', 'build', 'tests'))
exe = os.path.join(FOLDER, 'net_test.exe' if os.name == 'nt' else 'net_test')
OF_MOD = ['mod', 'shared_world']                            # programs of their own, with an imitated game
PARTS = ['messages', 'joining', 'world', 'links', 'lost', 'chests', 'things', 'fights', 'together', 'saves', 'addons', 'game']
if len(sys.argv) < 2:
    sys.path.insert(0, os.path.join(HERE, '..'))
    import build
    with ThreadPoolExecutor(3) as ex:
        plugins = [ex.submit(build.plugin, name, os.path.join(FOLDER, 'plugins')) for name in build.EXAMPLES + build.FOR_TESTS]
        program = ex.submit(build.visual_c, build.TESTS, exe, '/F 8388608')      # as much stack as on Linux: a part has several clients on it
        if os.path.isdir(build.SDK):
            PARTS += OF_MOD
            of_mod = [ex.submit(build.visual_c, [f'tests/{name}_test.cpp', 'client/network_pc.cpp'], os.path.join(FOLDER, name + '_test.exe'),
                                f'/I "{build.HERE}/tests/game_fake" /I "{build.SDK}/src"') for name in OF_MOD]
        else:
            of_mod = []
            print('without the ModdingSDK: the parts of the mod are left out')
    if not all([p.result() for p in [*plugins, *of_mod, program]]):
        sys.exit('NOT BUILT')


def part(name):                                            # every part is a program of its own, so they can run at once
    command = [os.path.join(FOLDER, name + '_test.exe')] if name in OF_MOD else [exe, name, os.path.join(FOLDER, 'plugins')]
    try:
        r = subprocess.run(command, timeout=90, capture_output=True, text=True)
    except subprocess.TimeoutExpired as e:
        so_far = e.stdout or ''                            # bytes on Linux, text on Windows
        so_far = so_far if isinstance(so_far, str) else so_far.decode(errors='replace')
        return f'-- {name}\n{so_far}FAIL  not finished after 90 seconds\n', 1
    crashed = '' if r.returncode in (0, 1) else f'FAIL  ended with {r.returncode}\n'
    return f'-- {name}\n{r.stdout}{r.stderr}{crashed}', r.returncode


with ThreadPoolExecutor(len(PARTS)) as ex:
    done = list(ex.map(part, PARTS))
print(''.join(text for text, _ in done), end='')


def long_lines():                                          # none longer than 160: see .clang-format
    for top in ('client', 'mod', 'server', 'ServerSDK', 'shared', 'tests', 'tools'):
        for folder, _, names in os.walk(os.path.join(HERE, '..', top)):
            for name in names:
                if name.endswith(('.cpp', '.hpp', '.h', '.py')):
                    with open(os.path.join(folder, name), encoding='utf-8') as f:
                        yield from (f'FAIL  {name}:{n} is too long' for n, line in enumerate(f, 1) if len(line.rstrip('\n')) > 160)


long = list(long_lines())
print('\n'.join(['-- length of lines', *long]))
bad = sum(rc != 0 for _, rc in done) + bool(long)
print(f'{bad} PARTS FAILED' if bad else 'ALL OK')
sys.exit(bad != 0)
