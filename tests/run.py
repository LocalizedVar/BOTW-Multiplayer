"""python -I tests/run.py : builds and runs the tests (Visual C++). Must end with ALL OK."""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import build  # noqa: E402

exe = os.path.join(HERE, '..', 'build', 'tests', 'net_test.exe')
with ThreadPoolExecutor(2) as ex:
    plugin = ex.submit(build.plugin, 'Welcome', os.path.join(HERE, '..', 'build', 'tests', 'plugins'))
    program = ex.submit(build.visual_c, ['tests/net_test.cpp', 'client/client.cpp', 'client/network_pc.cpp', *build.SERVER], os.path.abspath(exe))
if not (plugin.result() and program.result()):
    sys.exit('NOT BUILT')


def part(name):                                            # every part is a program of its own, so they can run at once
    r = subprocess.run([os.path.abspath(exe), name, os.path.join(HERE, '..', 'build', 'tests', 'plugins')], timeout=90, capture_output=True, text=True)
    return f'-- {name}\n{r.stdout}{r.stderr}', r.returncode


with ThreadPoolExecutor(7) as ex:
    done = list(ex.map(part, ['messages', 'joining', 'world', 'links', 'chests', 'saves', 'addons']))
print(''.join(text for text, _ in done), end='')
bad = sum(rc != 0 for _, rc in done)
print(f'{bad} PARTS FAILED' if bad else 'ALL OK')
sys.exit(bad != 0)
