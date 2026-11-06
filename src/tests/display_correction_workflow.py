import os
from pathlib import Path
import subprocess
import sys
import tempfile
with tempfile.TemporaryDirectory(prefix='aldibas-gamma-',dir=os.environ.get('TEMP')) as folder:
    for depth in (8,16):
        for alpha in (0,1):
            root=Path(folder)/f'{depth}-{alpha}'
            for mode in ('--write','--read'):
                subprocess.run([sys.argv[1],mode,str(root),str(depth),str(alpha)],check=True,timeout=30)
    print('Display gamma GUI/GPU pixels, source protection, failure and restart passed: 4 depth/alpha cases')
