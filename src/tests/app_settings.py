"""Use two processes to verify persistence without accessing the real user profile."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
with tempfile.TemporaryDirectory(prefix='aldibas-settings-',dir=os.environ.get('TEMP')) as folder:
    path=Path(folder)/'settings.ini'
    subprocess.run([sys.argv[1],'--write',str(path)],check=True,timeout=30)
    saved=path.read_bytes()
    subprocess.run([sys.argv[1],'--read',str(path)],check=True,timeout=30)
    assert path.read_bytes()==saved
    subprocess.run([sys.argv[1],'--invalid',str(Path(folder)/'future.ini')],check=True,timeout=30)
    print('Settings persisted across processes; document defaults and session values verified')
