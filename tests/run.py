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
PARTS = ['messages', 'joining', 'world', 'links', 'lost', 'chests', 'things', 'fights', 'together', 'saves', 'addons', 'game']
if len(sys.argv) < 2:
    sys.path.insert(0, os.path.join(HERE, '..'))
    import build
    with ThreadPoolExecutor(3) as ex:
        plugins = [ex.submit(build.plugin, name, os.path.join(FOLDER, 'plugins')) for name in build.EXAMPLES]
        program = ex.submit(build.visual_c, build.TESTS, exe, '/F 8388608')      # as much stack as on Linux: a part has several clients on it
        if os.path.isdir(build.SDK):
            PARTS.append('mod')
            of_mod = ex.submit(build.visual_c, ['tests/mod_test.cpp', 'client/network_pc.cpp'], os.path.join(FOLDER, 'mod_test.exe'), f'/I "{build.SDK}/src"')
        else:
            of_mod = program
            print('without the ModdingSDK: the part "mod" is left out')
    if not (all(p.result() for p in plugins) and program.result() and of_mod.result()):
        sys.exit('NOT BUILT')


def part(name):                                            # every part is a program of its own, so they can run at once
    command = [os.path.join(FOLDER, 'mod_test.exe')] if name == 'mod' else [exe, name, os.path.join(FOLDER, 'plugins')]
    try:
        r = subprocess.run(command, timeout=90, capture_output=True, text=True)
    except subprocess.TimeoutExpired as e:
        return f'-- {name}\n{(e.stdout or b"").decode(errors="replace")}FAIL  not finished after 90 seconds\n', 1
    return f'-- {name}\n{r.stdout}{r.stderr}', r.returncode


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
