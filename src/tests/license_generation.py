"""Reject malformed/missing license inputs before they can ship in a resource."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile

spec=importlib.util.spec_from_file_location("license_catalog",Path(sys.argv[1])/"cmake/generate_license_catalog.py")
module=importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
with tempfile.TemporaryDirectory(prefix="aldibas-license-build-") as temporary:
    root=Path(temporary)
    (root/"文書.txt").write_text("ねたろ\r\nCopyright\n",encoding="utf-8")
    manifest=root/"manifest.json"
    valid=[dict(id=309,title="本文",path="文書.txt")]
    manifest.write_text(json.dumps(valid),encoding="utf-8")
    module.generate(root,manifest,root/"out")
    assert (root/"out/documents/文書.txt").read_bytes()==(root/"文書.txt").read_bytes()
    extra=root/"extra.json"
    (root/"extra.txt").write_text("Development dependency notice",encoding="utf-8")
    extra.write_text(json.dumps([dict(id=310,title="開発用",path="extra.txt")]),encoding="utf-8")
    assert not (root/"out/documents/extra.txt").exists()
    module.generate(root,manifest,root/"extended",extra)
    assert (root/"extended/documents/extra.txt").read_bytes()==(root/"extra.txt").read_bytes()
    extra.write_text(json.dumps([dict(id=309,title="Duplicate",path="extra.txt")]),encoding="utf-8")
    try:module.generate(root,manifest,root/"extended",extra)
    except ValueError:pass
    else:raise AssertionError("duplicate id across manifests accepted")
    for entries in ([],valid*2,[dict(id=0,title="x",path="文書.txt")],
                    [dict(id=309,title="x",path="missing")],[dict(id=309,title="x",path="../escape")]):
        manifest.write_text(json.dumps(entries),encoding="utf-8")
        try:module.generate(root,manifest,root/"out")
        except (ValueError,OSError):pass
        else:raise AssertionError("invalid manifest accepted")
    for data in (b"",b"\xff",b"part\0hidden"):
        (root/"文書.txt").write_bytes(data)
        manifest.write_text(json.dumps(valid),encoding="utf-8")
        try:module.generate(root,manifest,root/"out")
        except (ValueError,UnicodeError):pass
        else:raise AssertionError("invalid text accepted")
print("UTF-8 source preservation, missing/duplicate/escaped inputs and invalid text rejected.")
