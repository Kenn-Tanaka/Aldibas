"""Read executable license resources as data; never execute the application.

Usage: python audit_resources.py repository build-directory
"""
import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
from pathlib import Path
import re
import sys
import tarfile
import xml.etree.ElementTree as ET

root, build = map(lambda p: Path(p).resolve(), sys.argv[1:3])
output = root / "analysis/licenses"
output.mkdir(parents=True, exist_ok=True)
kernel = C.WinDLL("kernel32", use_last_error=True)
kernel.LoadLibraryExW.argtypes = [W.LPCWSTR, W.HANDLE, W.DWORD]
kernel.LoadLibraryExW.restype = W.HMODULE
kernel.FreeLibrary.argtypes = [W.HMODULE]
callback = C.WINFUNCTYPE(W.BOOL, W.HMODULE, C.c_void_p, C.c_void_p, W.LPARAM)
kernel.EnumResourceNamesW.argtypes = [W.HMODULE, C.c_void_p, callback, W.LPARAM]
kernel.FindResourceW.argtypes = [W.HMODULE, C.c_void_p, C.c_void_p]
kernel.FindResourceW.restype = W.HRSRC
kernel.SizeofResource.argtypes = [W.HMODULE, W.HRSRC]
kernel.LoadResource.argtypes = [W.HMODULE, W.HRSRC]
kernel.LoadResource.restype = W.HGLOBAL
kernel.LockResource.argtypes = [W.HGLOBAL]
kernel.LockResource.restype = C.c_void_p
names = []
@callback
def visit(module, kind, name, parameter):
    names.append(name)
    return True

module = kernel.LoadLibraryExW(str(root/"Aldibas.exe"), None, 0x22)
if not module:
    raise C.WinError(C.get_last_error())
records, resources = [], []
expected = dict(enumerate(("LIBWEBP-COPYING.txt", "LIBWEBP-PATENTS.txt",
    "LIBAVIF-LICENSE.txt", "DAV1D-COPYING.txt", "DAV1D-X86INC-LICENSE.txt",
    "LIBYUV-LICENSE.txt", "LIBYUV-PATENTS.txt", "LIBYUV-AUTHORS.txt"), 301))
try:
    if not kernel.EnumResourceNamesW(module, 10, visit, 0):
        raise C.WinError(C.get_last_error())
    for name in names:
        info = kernel.FindResourceW(module, name, 10)
        size = kernel.SizeofResource(module, info)
        handle = kernel.LoadResource(module, info)
        data = C.string_at(kernel.LockResource(handle), size)
        resource_name = name if name <= 65535 else C.wstring_at(name)
        record = dict(id=resource_name, bytes=size, sha256=hashlib.sha256(data).hexdigest())
        if resource_name in expected:
            record["notice"] = expected[resource_name]
            record["matches_vendor_file"] = data == (root/"src/vendor"/expected[resource_name]).read_bytes()
            assert record["matches_vendor_file"]
        records.append(record)
        resources.append(data)
finally:
    kernel.FreeLibrary(module)
assert set(expected).issubset(r["id"] for r in records)
all_notices = b"\n".join(resources)

archives = []
for archive, member in (("jpegsrc.v9f.tar.gz", "jpeg-9f/README"),
                        ("dav1d-1.5.4.tar.gz", "dav1d-1.5.4/doc/PATENTS")):
    with tarfile.open(root/"src/vendor"/archive) as source:
        data = source.extractfile(member).read()
        archives.append(dict(archive=archive, member=member, bytes=len(data),
                             sha256=hashlib.sha256(data).hexdigest(),
                             contained_in_rcdata=data in all_notices))

# Build manifests identify the sources actually selected for this x64 build.
sources = set()
namespace = {"m": "http://schemas.microsoft.com/developer/msbuild/2003"}
for target in ("ijg_encoder", "avif_obj", "webp", "webpdecode", "webpencode", "webpdsp",
               "webputils", "sharpyuv", "webpdemux", "libwebpmux"):
    for project in build.rglob(target+".vcxproj"):
        if "fresh-vs" in project.parts:
            continue
        for item in ET.parse(project).findall(".//m:ClCompile", namespace):
            path = item.attrib.get("Include")
            if path and Path(path).is_file():
                sources.add(Path(path))
targets = json.loads((build/"dav1d-build/Release/meson-info/intro-targets.json").read_text())
for target in targets:
    if target["name"] in ("dav1d", "dav1d_bitdepth_8", "dav1d_bitdepth_16"):
        for group in target["target_sources"]:
            sources.update(Path(p) for p in group.get("sources", []) if Path(p).is_file())
copyrights = {}
for source in sorted(sources):
    header = source.read_text(encoding="utf-8", errors="replace").splitlines()[:42]
    for line in header:
        if re.search(r"copyright", line, re.I) and not re.search(r"copyright (notice|holders|owner)", line, re.I):
            cleaned = line.strip(" /*;\t")
            copyrights.setdefault(cleaned, []).append(str(source))

result = dict(date="2026-11-06", executable_sha256=hashlib.sha256((root/"Aldibas.exe").read_bytes()).hexdigest(),
    resources=records, source_archive_notices=archives,
    contains_two_orioles_notice=b"Two Orioles" in all_notices,
    contains_aom_patent_license=b"Alliance for Open Media Patent License" in all_notices,
    contains_ijg_1991_2024_notice=b"1991-2024, Thomas G. Lane, Guido Vollbeding" in all_notices,
    compiled_sources_inspected=len(sources), selected_source_copyrights=copyrights)
(output/"inventory.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
print(json.dumps({k:v for k,v in result.items() if k not in ("selected_source_copyrights",)}, ensure_ascii=False, indent=2))
