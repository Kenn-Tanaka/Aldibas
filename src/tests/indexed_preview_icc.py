"""Supply a synthetic linear RGB ICC to the native performance test."""
import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path
from gif_color import profile

icc=profile(1)
with tempfile.TemporaryDirectory(prefix='aldibas-preview-icc-') as folder:
    path=Path(folder)/'linear-rgb.icc';path.write_bytes(icc)
    print('ICC fixture: linear RGB, bytes=%d, sha256=%s' % (len(icc),hashlib.sha256(icc).hexdigest()),flush=True)
    subprocess.run([sys.argv[1],*sys.argv[2:],str(path)],check=True,timeout=220)
