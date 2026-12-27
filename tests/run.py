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
if len(sys.argv) < 2:
    sys.path.insert(0, os.path.join(HERE, '..'))
    import build
    with ThreadPoolExecutor(2) as ex:
        plugin = ex.submit(build.plugin, 'Welcome', os.path.join(FOLDER, 'plugins'))
        program = ex.submit(build.visual_c, build.TESTS, exe, '/F 8388608')      # as much stack as on Linux: a part has several clients on it
    if not (plugin.result() and program.result()):
        sys.exit('NOT BUILT')


def part(name):                                            # every part is a program of its own, so they can run at once
    try:
        r = subprocess.run([exe, name, os.path.join(FOLDER, 'plugins')], timeout=90, capture_output=True, text=True)
    except subprocess.TimeoutExpired as e:
        return f'-- {name}\n{(e.stdout or b"").decode(errors="replace")}FAIL  not finished after 90 seconds\n', 1
    return f'-- {name}\n{r.stdout}{r.stderr}', r.returncode


with ThreadPoolExecutor(9) as ex:
    done = list(ex.map(part, ['messages', 'joining', 'world', 'links', 'chests', 'things', 'fights', 'saves', 'addons']))
print(''.join(text for text, _ in done), end='')
bad = sum(rc != 0 for _, rc in done)
print(f'{bad} PARTS FAILED' if bad else 'ALL OK')
sys.exit(bad != 0)
