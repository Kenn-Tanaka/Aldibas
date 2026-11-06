"""Retain leading copyright/license comments from fixed bundled codec sources.

Include the core source/header trees conservatively (including unused CPU
variants); no test images, tools or external codec submodules are inspected.
The complete upstream COPYING/LICENSE/PATENTS remain separate documents.
"""
import argparse
from pathlib import Path
import re
import tarfile

ARCHIVES = (
    ("jpegsrc.v9f.tar.gz", "jpeg-9f/", ()),
    ("libwebp-v1.6.0.tar.gz", "libwebp-1.6.0/", ("src/", "sharpyuv/")),
    ("libavif-v1.4.2.tar.gz", "libavif-1.4.2/", ("src/", "include/", "third_party/libyuv/")),
    ("dav1d-1.5.4.tar.gz", "dav1d-1.5.4/", ("src/", "include/")),
)

def generate(vendor):
    documents = {}
    for archive, prefix, trees in ARCHIVES:
        if not trees:  # IJG's complete README is retained separately.
            continue
        with tarfile.open(vendor/archive) as source:
            for member in sorted(source.getmembers(), key=lambda m: m.name):
                relative = member.name.removeprefix(prefix)
                if (not member.isfile() or not member.name.startswith(prefix)
                    or not relative.startswith(trees)
                    or Path(relative).suffix not in (".c", ".h", ".asm")):
                    continue
                text = source.extractfile(member).read().decode("utf-8-sig")
                match = re.match(r"\s*(/\*.*?\*/|(?:(?://|;)[^\n]*\n)+)", text, re.S)
                if match and "copyright" in match[1].lower():
                    block = match[1].replace("\r\n", "\n").strip()
                    documents.setdefault((archive, block), []).append(relative)
    lines = ["Additional notices from bundled codec source headers", "",
             "These notices supplement, and do not replace, upstream licenses.",
             "Core trees are covered conservatively, including CPU variants that",
             "may not be linked in this build. File names document provenance;",
             "their inclusion does not imply that every listed file is linked.", ""]
    for (archive, block), paths in documents.items():
        lines += ["="*72, archive, "Files: " + ", ".join(paths), "", block, ""]
    return "\n".join(lines)

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("vendor", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text = generate(args.vendor)
    for archive, member, filename in (
        ("jpegsrc.v9f.tar.gz", "jpeg-9f/README", "IJG-README.txt"),
        ("dav1d-1.5.4.tar.gz", "dav1d-1.5.4/doc/PATENTS", "DAV1D-PATENTS.txt")):
        with tarfile.open(args.vendor/archive) as source:
            data = source.extractfile(member).read()
        if args.check:
            if (args.vendor/filename).read_bytes() != data:
                raise SystemExit(filename+": differs from the fixed source archive")
        else:
            (args.vendor/filename).write_bytes(data)
    if args.check:
        if args.output.read_text(encoding="utf-8") != text:
            raise SystemExit("Source copyright notices are stale: regenerate SOURCE-COPYRIGHTS.txt")
    else:
        args.output.write_text(text, encoding="utf-8", newline="\n")
