"""Generate resource index and companion documents from one UTF-8 manifest."""
import argparse
import hashlib
import json
from pathlib import Path

def write_bytes(path, data):
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)

def generate(root, manifest, output, additional_manifest=None):
    entries = json.loads(manifest.read_text(encoding="utf-8"))
    if additional_manifest is not None:
        entries.extend(json.loads(additional_manifest.read_text(encoding="utf-8")))
    ids, names = set(), set()
    header = ["#pragma once", "namespace aldibas {", "struct LicenseEntry {int id; const wchar_t* title;};",
              "inline constexpr LicenseEntry LicenseEntries[]{"]
    rc = ["#pragma code_page(65001)"]
    receipt = []
    output.mkdir(parents=True, exist_ok=True)
    documents = output/"documents"
    documents.mkdir(exist_ok=True)
    for entry in entries:
        number, title, relative = entry["id"], entry["title"], entry["path"]
        source = (root/relative).resolve()
        if not source.is_relative_to(root.resolve()):
            raise ValueError("License source escapes repository")
        data = source.read_bytes()
        text = data.decode("utf-8-sig")
        if (not text.strip() or "\0" in text or not title or "\0" in title
            or type(number) is not int or number < 1 or number > 65535 or number in ids
            or source.name in names):
            raise ValueError("Invalid/duplicate/empty license entry")
        ids.add(number)
        names.add(source.name)
        header.append("    {"+str(number)+", L"+json.dumps(title, ensure_ascii=False)+"},")
        rc.append(f'{number} RCDATA "{source.as_posix()}"')
        # Preserve source bytes in the companion directory, including any BOM.
        write_bytes(documents/source.name, data)
        receipt.append(dict(entry, bytes=len(data), sha256=hashlib.sha256(data).hexdigest()))
    if not entries:
        raise ValueError("Empty license manifest")
    header += ["};", "}"]
    write_bytes(output/"LicenseCatalog.h", ("\n".join(header)+"\n").encode("utf-8"))
    write_bytes(output/"LicenseCatalog.rc", ("\n".join(rc)+"\n").encode("utf-8"))
    write_bytes(output/"catalog.json", (json.dumps(receipt,ensure_ascii=False,indent=2)+"\n").encode("utf-8"))
    return [str((root/e["path"]).resolve()) for e in entries]

if __name__ == "__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("root",type=Path)
    parser.add_argument("manifest",type=Path)
    parser.add_argument("output",type=Path)
    parser.add_argument("additional_manifest", nargs="?", type=Path)
    args=parser.parse_args()
    print(";".join(generate(args.root,args.manifest,args.output,args.additional_manifest)),end="")
