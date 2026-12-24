"""python -I build.py [server] [mod] [dev]     without a name: server and mod

server  build/server/BOTW-Multiplayer-Server.exe (Visual C++)
mod     build/mod/exefs, for the game (devkitA64 and the ModdingSDK: next to this folder, or where $BOTW_MODDING_SDK says)
dev     build/dev/exefs, the same with the remote control for tests. Never give it to anyone
"""
import glob
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.environ.get('BOTW_MODDING_SDK', os.path.join(HERE, '..', 'BOTW-ModdingSDK'))


SERVER = ['server/server.cpp', 'server/accounts.cpp', 'server/config.cpp', 'server/plugins.cpp']


def visual_c(sources, exe, more=''):
    vc = sorted(glob.glob(r'C:\Program Files*\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat'))
    if not vc:
        sys.exit('no Visual C++ found')
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        bat = os.path.join(tmp, 'build.bat')
        with open(bat, 'w') as f:
            f.write(f'@call "{vc[-1]}" >nul 2>nul\n@cl /nologo /std:c++20 /EHsc /O2 /W4 /WX /MT /DWIN32_LEAN_AND_MEAN /DNOMINMAX '
                    + ' '.join(f'"{os.path.join(HERE, s)}"' for s in sources) + f' /Fe:"{exe}" /Fo:"{tmp}\\\\" {more} ws2_32.lib bcrypt.lib\n')
        r = subprocess.run(['cmd', '/c', bat], capture_output=True, text=True, cwd=tmp)
    if r.returncode:
        print(r.stdout + r.stderr)
    return r.returncode == 0


def server():
    out = os.path.join(HERE, 'build', 'server')
    return visual_c(['server/main.cpp', *SERVER], os.path.join(out, 'BOTW-Multiplayer-Server.exe')) and plugin('Welcome', os.path.join(out, 'plugins'))


def plugin(name, folder):
    return visual_c([f'server/plugins_src/{name}/{name}.cpp'], os.path.join(folder, name + '.dll'), '/LD')


def mod(folder='mod', defines=()):
    sys.path.insert(0, os.path.join(SDK, 'build_tools'))
    import sdk
    return sdk.build(os.path.join(HERE, 'build', folder), 'Multiplayer', [os.path.join(HERE, 'mod'), os.path.join(HERE, 'client')], [HERE], defines)


def dev():
    return mod('dev', ['-DMOD_DEV=1'])


if __name__ == '__main__':
    parts = {'server': server, 'mod': mod, 'dev': dev}
    for name in sys.argv[1:] or ['server', 'mod']:
        ok = parts[name]() if name in parts else sys.exit(__doc__)
        print(name, 'built' if ok else 'FAILED')
        if not ok:
            sys.exit(1)
