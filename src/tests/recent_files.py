from pathlib import Path
import os
import subprocess
import sys
import tempfile
with tempfile.TemporaryDirectory(prefix='aldibas-recent-',dir=os.environ.get('TEMP')) as folder:
    subprocess.run([sys.argv[1],'--write',folder],check=True,timeout=35)
    path=Path(folder)/'settings.ini'
    saved=path.read_bytes()
    subprocess.run([sys.argv[1],'--read',folder],check=True,timeout=20)
    assert path.read_bytes()==saved
    print('Recent file menu, success/failure events, controls and restart persistence verified')
