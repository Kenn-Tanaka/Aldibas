"""Run vendored Meson with the MSVC environment and explicit build tools.

Avoid unrelated Unix utility directories in PATH (old patch/link executables
can take precedence over Windows tools). Meson's --vsenv supplies the SDK.
"""
import os
from pathlib import Path
import subprocess
import sys

env=os.environ.copy()
windows=Path(os.environ['SYSTEMROOT'])
env['PATH']=os.pathsep.join((str(windows/'System32'),str(windows),str(Path(sys.executable).parent)))
env['PYTHONUTF8']='0' # Native MSVC diagnostics use the Windows ANSI code page.
env['PYTHONIOENCODING']='utf-8'
env['VSLANG']='1033'
raise SystemExit(subprocess.call([sys.executable,*sys.argv[1:]],env=env))
