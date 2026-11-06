from pathlib import Path
import os
import subprocess
import sys
import tempfile
from gif_color import profile

with tempfile.TemporaryDirectory(prefix='aldibas-profile-watch-',dir=os.environ.get('TEMP')) as folder:
    root=Path(folder)
    (root/'linear.icc').write_bytes(profile(1))
    (root/'gamma.icc').write_bytes(profile(1.8))
    for depth in (8,16):
        for alpha in (0,1):
            subprocess.run([sys.argv[1],root,str(depth),str(alpha),'--watch'],check=True,timeout=20)
print('Background ICC changes and modal previews passed: 4 native-depth/alpha conditions')
