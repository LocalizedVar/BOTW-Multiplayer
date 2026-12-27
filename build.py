"""python -I build.py [server] [linux] [mod] [dev] [sdk]     without a name: server and mod

server  build/server/BOTW-Multiplayer-Server.exe (Visual C++)
linux   build/BOTW-Multiplayer-Server-linux-x86_64.tar.gz and -arm64.tar.gz, made on any PC with zig: $ZIG, or in the PATH, or fetched by uv.
        Also build/linux/<machine>/tests, for tests/run.py on such a machine
mod     build/mod/exefs, for the game (devkitA64 and the ModdingSDK: next to this folder, or where $BOTW_MODDING_SDK says)
dev     build/dev/exefs, the same with the remote control for tests. Never give it to anyone
sdk     build/BOTW-Multiplayer-ServerSDK.zip, for people who write plugins
"""
import glob
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.environ.get('BOTW_MODDING_SDK', os.path.join(HERE, '..', 'BOTW-ModdingSDK'))
SDK_COMMIT = '3d15ff4'                                     # raise it when the mod uses something newer


SERVER = ['server/server.cpp', 'server/together.cpp', 'server/party.cpp', 'server/accounts.cpp', 'server/config.cpp', 'server/plugins.cpp']
TESTS = ['tests/net_test.cpp', 'client/client.cpp', 'client/network_pc.cpp', *SERVER]
EXAMPLES = ['Welcome', 'HideAndSeek', 'Hunt']                       # only the first comes with the server
FOR_TESTS = ['Commands']
LINUX = {'x86_64': 'x86_64-linux-gnu.2.28', 'arm64': 'aarch64-linux-gnu.2.28'}     # runs with this glibc and later: Debian 10, Ubuntu 20.04, RHEL 8
ZIG_VERSION = '0.17.1'


def visual_c(sources, exe, more=''):
    vc = sorted(glob.glob(r'C:\Program Files*\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat'))
    if not vc:
        sys.exit('no Visual C++ found')
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        bat = os.path.join(tmp, 'build.bat')
        with open(bat, 'w') as f:
            f.write(f'@call "{vc[-1]}" >nul 2>nul\n@cl /nologo /std:c++20 /utf-8 /EHsc /O2 /W4 /WX /MT /DWIN32_LEAN_AND_MEAN /DNOMINMAX /I "{HERE}" '
                    + ' '.join(f'"{os.path.join(HERE, s)}"' for s in sources) + f' /Fe:"{exe}" /Fo:"{tmp}\\\\" {more} ws2_32.lib bcrypt.lib\n')
        r = subprocess.run(['cmd', '/c', bat], capture_output=True, text=True, cwd=tmp)
    if r.returncode:
        print(r.stdout + r.stderr)
    return r.returncode == 0


def server():
    out = os.path.join(HERE, 'build', 'server')
    return visual_c(['server/main.cpp', *SERVER], os.path.join(out, 'BOTW-Multiplayer-Server.exe')) and plugin('Welcome', os.path.join(out, 'plugins'))


def source_of(name):                                       # of a plugin: an example, or the one the tests need
    return f'tests/{name}.cpp' if name in FOR_TESTS else f'ServerSDK/examples/{name}.cpp'


def plugin(name, folder):
    return visual_c([source_of(name)], os.path.join(folder, name + '.dll'), '/LD')


def zig():
    found = os.environ.get('ZIG') or shutil.which('zig')
    if found:
        return [found]
    if not shutil.which('uv'):
        sys.exit('no zig found, and no uv to fetch it')
    return ['uv', 'run', '--no-project', '--with', f'ziglang=={ZIG_VERSION}', 'python', '-m', 'ziglang']


def linux_c(machine, sources, out, *more):
    os.makedirs(os.path.dirname(out), exist_ok=True)
    r = subprocess.run([*zig(), 'c++', '-target', LINUX[machine], '-std=c++20', '-O2', '-Wall', '-Wextra', '-Werror', '-I', HERE,
                        '-fvisibility=hidden', '-s', '-pthread',
                        *(os.path.join(HERE, s) for s in sources), '-o', out, '-ldl', *more], capture_output=True, text=True)
    if r.returncode:
        print(r.stdout + r.stderr)
    return r.returncode == 0


def linux():
    jobs = []
    with ThreadPoolExecutor(3) as ex:
        for machine in LINUX:
            at = os.path.join(HERE, 'build', 'linux', machine)
            jobs += [ex.submit(linux_c, machine, ['server/main.cpp', *SERVER], os.path.join(at, 'BOTW-Multiplayer-Server')),
                     ex.submit(linux_c, machine, TESTS, os.path.join(at, 'tests', 'net_test'), '-Wno-missing-designated-field-initializers'),
                     *(ex.submit(linux_c, machine, [source_of(name)], os.path.join(at, 'tests', 'plugins', name + '.so'), '-shared', '-fPIC')
                       for name in EXAMPLES + FOR_TESTS)]
    if not all(j.result() for j in jobs):
        return False
    for machine in LINUX:
        package(machine)
    return True


def package(machine):                                      # the marks "may be run" are set here: a copy from Windows has none
    at = os.path.join(HERE, 'build', 'linux', machine)
    with tarfile.open(os.path.join(HERE, 'build', f'BOTW-Multiplayer-Server-linux-{machine}.tar.gz'), 'w:gz') as tar:
        for name, source, mode in [('BOTW-Multiplayer-Server', os.path.join(at, 'BOTW-Multiplayer-Server'), 0o755),
                                   ('plugins/Welcome.so', os.path.join(at, 'tests', 'plugins', 'Welcome.so'), 0o644),
                                   ('botw-server.service', os.path.join(HERE, 'server', 'linux', 'botw-server.service'), 0o644)]:
            with open(source, 'rb') as f:
                data = f.read()
            info = tarfile.TarInfo('botw-server/' + name)
            info.size, info.mode, info.mtime = len(data), mode, int(os.path.getmtime(source))
            tar.addfile(info, io.BytesIO(data))


def sdk_is_there():                                        # and not older than what the mod is written for
    if not os.path.isdir(SDK):
        sys.exit(f'no ModdingSDK in {os.path.abspath(SDK)}')
    r = subprocess.run(['git', '-C', SDK, 'merge-base', '--is-ancestor', SDK_COMMIT, 'HEAD'], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f'the ModdingSDK is too old: this needs commit {SDK_COMMIT} or a later one. {r.stderr.strip()}')


def mod(folder='mod', defines=()):
    sdk_is_there()
    sys.path.insert(0, os.path.join(SDK, 'build_tools'))
    import sdk
    return sdk.build(os.path.join(HERE, 'build', folder), 'Multiplayer', [os.path.join(HERE, 'mod'), os.path.join(HERE, 'client')], [HERE], defines,
                     versions=sdk.VERSIONS)


def sdk_zip():
    with zipfile.ZipFile(os.path.join(HERE, 'build', 'BOTW-Multiplayer-ServerSDK.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
        for name in ['README.md', 'plugin.h', 'build.py', *(f'examples/{e}.cpp' for e in EXAMPLES)]:
            z.write(os.path.join(HERE, 'ServerSDK', name), 'ServerSDK/' + name)
    return True


def dev():
    return mod('dev', ['-DMOD_DEV=1'])


if __name__ == '__main__':
    parts = {'server': server, 'linux': linux, 'mod': mod, 'dev': dev, 'sdk': sdk_zip}
    for name in sys.argv[1:] or ['server', 'mod']:
        ok = parts[name]() if name in parts else sys.exit(__doc__)
        print(name, 'built' if ok else 'FAILED')
        if not ok:
            sys.exit(1)
