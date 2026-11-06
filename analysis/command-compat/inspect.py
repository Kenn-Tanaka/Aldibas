"""Read Dibas32 menu/accelerator resources without running or modifying it."""
from pathlib import Path
import hashlib
import json
import struct
import pefile

HERE = Path(__file__).resolve().parent
target = HERE.parents[1] / "dibas" / "DIBAS32.EXE"
pe = pefile.PE(str(target))
menus, accelerators = [], []

def name(entry):
    return str(entry.name) if entry.name else entry.id

def menu(data):
    version, extra = struct.unpack_from("<HH", data)
    if version:
        raise ValueError("Expected standard menu resource")
    pos = 4 + extra
    def items():
        nonlocal pos
        result = []
        while True:
            flags = struct.unpack_from("<H", data, pos)[0]
            pos += 2
            command = None
            if not flags & 0x10:
                command = struct.unpack_from("<H", data, pos)[0]
                pos += 2
            end = pos
            while data[end:end+2] != b"\0\0":
                end += 2
            text = data[pos:end].decode("utf-16le")
            pos = end + 2
            item = dict(command=command, text=text)
            if flags & 0x10:
                item["children"] = items()
            result.append(item)
            if flags & 0x80:
                return result
    return items()

for kind in pe.DIRECTORY_ENTRY_RESOURCE.entries:
    if kind.id not in (4, 9):
        continue
    for entry in kind.directory.entries:
        for language in entry.directory.entries:
            resource = language.data.struct
            data = pe.get_data(resource.OffsetToData, resource.Size)
            if kind.id == 4:
                menus.append(dict(name=name(entry), language=language.id, items=menu(data)))
            else:
                rows = []
                for offset in range(0, len(data), 8):
                    flags, key, command, _ = struct.unpack_from("<HHHH", data, offset)
                    rows.append(dict(flags=flags, key=key, command=command))
                accelerators.append(dict(name=name(entry), language=language.id, items=rows))

result = dict(sha256=hashlib.sha256(target.read_bytes()).hexdigest(),
              menus=menus, accelerators=accelerators,
              note="Resources only; runtime behavior is not inferred from labels.")
(HERE / "resources.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
for group in accelerators:
    print("ACCEL", group["name"], group["items"])
for group in menus:
    def visit(items):
        for item in items:
            if item["command"] in (119, 122, 201, *range(145, 158), *range(800, 807)):
                print(item["command"], item["text"])
            visit(item.get("children", []))
    visit(group["items"])
