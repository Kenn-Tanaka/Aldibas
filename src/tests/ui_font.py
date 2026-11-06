import pathlib, subprocess, sys, tempfile
with tempfile.TemporaryDirectory(prefix="aldibas-font-") as folder:
    config = str(pathlib.Path(folder) / "settings.ini")
    for mode in ("--core", "--write", "--read"):
        subprocess.run([sys.argv[1], mode, config], check=True, timeout=40)
