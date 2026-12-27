"""python -I build.py <source.cpp> [folder]     makes a server plugin: <source>.dll on Windows, <source>.so on Linux

Windows: Visual C++, found by itself. Linux: $CXX, or c++.
"""
import glob
import os
import subprocess
import sys
import tempfile


def main():
    if not 2 <= len(sys.argv) <= 3 or not os.path.isfile(sys.argv[1]):
        sys.exit(__doc__)
    source = os.path.abspath(sys.argv[1])
    out = os.path.join(os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else '.'), os.path.splitext(os.path.basename(source))[0])
    if os.name != 'nt':
        return subprocess.call([os.environ.get('CXX', 'c++'), '-std=c++20', '-O2', '-Wall', '-shared', '-fPIC', '-fvisibility=hidden', source,
                                '-o', out + '.so'])
    vc = sorted(glob.glob(r'C:\Program Files*\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat'))
    if not vc:
        sys.exit('no Visual C++ found')
    with tempfile.TemporaryDirectory() as tmp:             # what else the compiler makes stays in there
        bat = os.path.join(tmp, 'build.bat')
        with open(bat, 'w') as f:
            f.write(f'@call "{vc[-1]}" >nul 2>nul\n@cl /nologo /std:c++20 /utf-8 /EHsc /O2 /W4 /MT /LD "{source}" /Fe:"{out}.dll" /Fo:"{tmp}\\\\" '
                    f'/link /IMPLIB:"{tmp}\\plugin.lib"\n')
        return subprocess.call(['cmd', '/c', bat], cwd=tmp)


sys.exit(main())
