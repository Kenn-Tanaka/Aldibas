"""Verify actual app resource bytes and companion legal documents; no execution."""
import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
from pathlib import Path
import sys

root, executable = map(Path, sys.argv[1:3])
entries=json.loads((root/"src/legal/documents.json").read_text(encoding="utf-8"))
if len(sys.argv) > 3:
    entries.extend(json.loads(Path(sys.argv[3]).read_text(encoding="utf-8")))
kernel=C.WinDLL("kernel32",use_last_error=True)
kernel.LoadLibraryExW.argtypes=[W.LPCWSTR,W.HANDLE,W.DWORD]
kernel.LoadLibraryExW.restype=W.HMODULE
kernel.FindResourceW.argtypes=[W.HMODULE,C.c_void_p,C.c_void_p]
kernel.FindResourceW.restype=W.HRSRC
kernel.SizeofResource.argtypes=[W.HMODULE,W.HRSRC]
kernel.LoadResource.argtypes=[W.HMODULE,W.HRSRC]
kernel.LoadResource.restype=W.HGLOBAL
kernel.LockResource.argtypes=[W.HGLOBAL]
kernel.LockResource.restype=C.c_void_p
kernel.FreeLibrary.argtypes=[W.HMODULE]
module=kernel.LoadLibraryExW(str(executable.resolve()),None,0x22)
if not module:raise C.WinError(C.get_last_error())
receipt=[]
try:
    expected = {Path(entry["path"]).name for entry in entries}
    assert {p.name for p in (executable.parent/"licenses").iterdir() if p.is_file()} == expected
    for entry in entries:
        data=(root/entry["path"]).read_bytes()
        resource=kernel.FindResourceW(module,entry["id"],10)
        assert resource, entry["path"]
        actual=C.string_at(kernel.LockResource(kernel.LoadResource(module,resource)),kernel.SizeofResource(module,resource))
        assert actual==data,("app resource",entry["path"])
        assert (executable.parent/"licenses"/Path(entry["path"]).name).read_bytes()==data,("companion",entry["path"])
        assert "history" not in entry["path"]
        receipt.append(dict(entry,bytes=len(data),sha256=hashlib.sha256(data).hexdigest()))
finally:
    kernel.FreeLibrary(module)
print(json.dumps(receipt,ensure_ascii=True,indent=2))
