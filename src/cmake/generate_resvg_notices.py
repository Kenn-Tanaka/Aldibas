"""Collect notices from the pinned resvg build graph and Rust std component."""
import argparse
from collections import defaultdict
from hashlib import sha256
from pathlib import Path
import re
import tarfile


PACKAGE = re.compile(r"^([\w-]+) v([\d.]+).*?\|(.+?)(?: \(\*\))?$")
LEGAL = re.compile(r"^(license|copyright|copying|notice|authors|third[-_ ]party)", re.I)
HEADER = re.compile(r"\s*(/\*.*?\*/|(?://[^\n]*\n)+)", re.S)
WORKSPACE = {"resvg", "resvg-capi", "svgtypes", "usvg"}
RUST_STD_SHA256 = "7d33f4eb9b5c8c7a50b40c3c1751caf4d116c54eb4d35cd68a0a20c2cd5bf22b"
# Versions and digests from Rust 1.85.1's library/Cargo.lock.
RUST_RUNTIME_CRATES = {
    "cfg-if-1.0.0": "baf1de4339761588bc0619e3cbc0120ee582ebb74b53b4efbf79117bd2da40fd",
    "compiler_builtins-0.1.140": "df14d41c5d172a886df3753d54238eefb0f61c96cbd8b363c33ccc92c457bee3",
    "hashbrown-0.15.2": "bf151400ff0baff5465007dd2f3e717f3fe502074ca563069ce3a6629d07b289",
    "rustc-demangle-0.1.24": "719b953e2095829ee67db738b3bfa9fa368c94900df327b3f07fe6e794d2fe1f",
}


def read_text(path):
    return path.read_text(encoding="utf-8-sig")


def create_notices(root, graph):
    packages = {}
    for line in read_text(graph).splitlines():
        match = PACKAGE.fullmatch(line)
        if not match:
            raise ValueError(f"Unrecognized Cargo tree row: {line}")
        name, version, expression = match.groups()
        value = (version, expression)
        if packages.setdefault(name, value) != value:
            raise ValueError(f"Multiple versions or licenses for {name}")
    if not WORKSPACE.issubset(packages):
        raise ValueError("The supplied Cargo graph is missing resvg workspace packages")

    texts = defaultdict(list)
    headers = defaultdict(set)
    for name, (version, _) in sorted(packages.items()):
        tag = f"{name} {version}"
        path = root / ("crates" if name in WORKSPACE else "vendor")
        path /= "c-api" if name == "resvg-capi" else name
        sources = [f for f in sorted(path.iterdir()) if f.is_file() and LEGAL.match(f.name)]
        if not any(re.match(r"LICENSE|COPYING", f.name, re.I) for f in sources):
            raise ValueError(f"No license text for {tag}")
        for file in sources:
            texts[read_text(file)].append(f"{tag}/{file.name}")
        for file in sorted((*path.glob("*.rs"), *path.glob("src/**/*.rs"))):
            match = HEADER.match(read_text(file))
            if match and "copyright" in match[1].lower():
                headers[match[1].strip()].add(tag)
    texts[read_text(root / "AUTHORS")].append("resvg workspace/AUTHORS")

    lines = [
        "resvg 0.50.0 and vendored dependency notices", "",
        "Source: https://github.com/linebender/resvg/releases/tag/v0.50.0",
        "Cargo: resvg-capi, x86_64-pc-windows-msvc, no default features, text and system-fonts.",
        "The graph includes build dependencies and proc macros conservatively.",
        "Windows fonts are installed by the OS or the user. Test fonts are excluded.",
        "Aldibas modifies the drop-shadow work area and SVG worker diagnostics.",
        "Where Apache-2.0 is offered as an alternative, Aldibas uses Apache-2.0;",
        "additional Unicode-3.0 terms are retained where required. All supplied",
        "alternative license texts are included below for reference.", "",
    ]
    lines.extend(f"{name} {version} | {expression}" for name, (version, expression) in sorted(packages.items()))
    for body, origins in texts.items():
        lines.extend(("", "=" * 72, *origins, "", body.rstrip("\n")))
    lines.extend(("", "=" * 72, "Additional source-file copyright notices"))
    for body, origins in sorted(headers.items()):
        lines.extend(("", ", ".join(sorted(origins)), body))
    return "\n".join(lines) + "\n"


def verified_archive(path, expected):
    if sha256(path.read_bytes()).hexdigest() != expected:
        raise ValueError(f"Archive checksum mismatch: {path.name}")
    return tarfile.open(path)


def create_rust_notices(component, crate_archives):
    prefix = "rust-std-1.85.1-x86_64-pc-windows-msvc/"
    lines = ["Rust 1.85.1 Windows x64 standard-library distribution notices", "",
             "Source: https://static.rust-lang.org/dist/" + prefix[:-1] + ".tar.xz",
             "The complete upstream component notices include material for code",
             "that may not be linked into Aldibas."]
    with verified_archive(component, RUST_STD_SHA256) as archive:
        for name in ("COPYRIGHT", "LICENSE-APACHE", "LICENSE-MIT"):
            with archive.extractfile(prefix + name) as file:
                body = file.read().decode("utf-8").replace("\r\n", "\n")
            lines.extend(("", "=" * 72, name, "", body.rstrip("\n")))
    lines.extend(("", "Pinned runtime crates from Rust 1.85.1 library/Cargo.lock:"))
    for crate, digest in RUST_RUNTIME_CRATES.items():
        with verified_archive(crate_archives / (crate + ".crate"), digest) as archive:
            members = [m for m in archive.getmembers() if m.isfile() and
                       Path(m.name).parent.as_posix() == crate and LEGAL.match(Path(m.name).name)]
            if not members:
                raise ValueError(f"No license text for {crate}")
            for member in sorted(members, key=lambda m: m.name):
                body = archive.extractfile(member).read().decode("utf-8-sig").replace("\r\n", "\n")
                lines.extend(("", "=" * 72, member.name, "", body.rstrip("\n")))
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("cargo_graph", type=Path)
    parser.add_argument("rust_std_archive", type=Path)
    parser.add_argument("rust_crate_archives", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    (args.destination / "RESVG-NOTICES.txt").write_text(
        create_notices(args.source, args.cargo_graph), encoding="utf-8", newline="\n")
    (args.destination / "RUST-STD-NOTICES.txt").write_text(
        create_rust_notices(args.rust_std_archive, args.rust_crate_archives), encoding="utf-8", newline="\n")
