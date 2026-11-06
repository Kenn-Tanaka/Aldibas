"""Dibas32 の読み取り専用の解析補助。Python 3 + pefile + objdump が必要。"""
from pathlib import Path
import hashlib
import json
import struct
import subprocess
import pefile

HERE = Path(__file__).resolve().parent
TARGET = HERE.parents[1] / "dibas" / "DIBAS32.EXE"
pe = pefile.PE(str(TARGET))
base = pe.OPTIONAL_HEADER.ImageBase

def read(va, size):
    return pe.get_data(va - base, size)

commands = []
for command in (102, 103, 104, 110, 111, 118, 119, 120, 197, 198, 199, 201):
    index = read(0x443344 + command - 102, 1)[0]
    handler = struct.unpack("<I", read(0x4433ac + index * 4, 4))[0]
    # ジャンプテーブル直後も正しい命令境界から逆アセンブルする。
    output = subprocess.check_output([
        "objdump", "-d", "-Mintel", f"--start-address={handler}",
        f"--stop-address={handler + 32}", str(TARGET),
    ], text=True, encoding="utf-8", errors="replace")
    commands.append(dict(command=command, index=index, handler=hex(handler),
                         disassembly=output))
(HERE / "commands.json").write_text(json.dumps(commands, indent=2), encoding="utf-8")

evidence = dict(
    binary="dibas/DIBAS32.EXE", size=TARGET.stat().st_size,
    sha256=hashlib.sha256(TARGET.read_bytes()).hexdigest(),
    machine=hex(pe.FILE_HEADER.Machine), image_base=hex(base),
    exported_tab_procedures=[dict(name=s.name.decode("ascii"), va=hex(base+s.address))
        for s in pe.DIRECTORY_ENTRY_EXPORT.symbols
        if s.name and b"TabCtl" in s.name],
    note="Addresses are virtual addresses, not file offsets. Original executable is not run.",
)
(HERE / "evidence.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")
print(json.dumps(evidence, indent=2))
