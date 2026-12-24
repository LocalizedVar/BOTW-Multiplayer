"""python -I tests/run.py : builds and runs the tests (Visual C++). Must end with ALL OK."""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..'))
import build  # noqa: E402

exe = os.path.join(HERE, '..', 'build', 'tests', 'net_test.exe')
if not build.visual_c(['tests/net_test.cpp', 'client/client.cpp', 'client/network_pc.cpp', 'server/server.cpp'], os.path.abspath(exe)):
    sys.exit('NOT BUILT')
sys.exit(subprocess.run([os.path.abspath(exe)], timeout=90).returncode)
