"""Build the approved Windows x64 resvg configuration from a local archive."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile

from generate_resvg_notices import PACKAGE


TARGET = "x86_64-pc-windows-msvc"
FEATURES = "text,system-fonts"
SOURCE_ROOT = "resvg-0.50.0"
SOURCE_SHA256 = "816086c4173ea575807a8a3cb6c13c44dcc989710a214f265ca3058471496d3c"
RUST_VERSION = "1.85.1"
RUST_COMMIT = "4eb161250e340c8f48f66e2b929ef4a5bed7c181"
RUST_LIBRARIES = {
    "liballoc-67816722dd9fe4c0.rlib": "07e28e7368b50cf66cd080ac0aafdb39dae878d1e2e1f406ea897aea16fabfd9",
    "libcompiler_builtins-34b1b72af8949504.rlib": "1a3acbda24af5e5a9b56347472a39fdb80921d3d5a0dc2ea2b8fed6777223d64",
    "libcore-a965a0d7d3d42ff3.rlib": "2a7eb944a9b643bc86e46a1a54dd4a03b85e366b91c0a3a9e7d04af2d1e2e592",
    "libstd-dd4d958a589b8369.rlib": "cbe444aa0bc495696d42fca8df6979e76886b0c39274041351426982a2f44635",
}


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def capture(command, **kwargs):
    return subprocess.check_output(command, text=True, encoding="utf-8", **kwargs).strip()


def check_toolchain(cargo, rustc):
    version = capture([rustc, "-vV"])
    details = dict(line.split(": ", 1) for line in version.splitlines()[1:])
    cargo_version = capture([cargo, "-V"])
    if (details.get("release"), details.get("commit-hash"), details.get("host")) != (
        RUST_VERSION, RUST_COMMIT, TARGET
    ) or not cargo_version.startswith(f"cargo {RUST_VERSION} "):
        raise ValueError(f"resvg requires the official {TARGET} Rust/Cargo {RUST_VERSION}")
    libdir = Path(capture([rustc, "--print", "target-libdir", "--target", TARGET]))
    for filename, expected in RUST_LIBRARIES.items():
        if sha256(libdir / filename) != expected:
            raise ValueError(f"Unexpected Rust target library: {filename}")
    return cargo_version


def extract_source(source_archive, destination):
    with tarfile.open(source_archive) as archive:
        for member in archive:
            path = (destination / member.name).resolve()
            if not path.is_relative_to(destination / SOURCE_ROOT):
                raise ValueError(f"Unexpected resvg archive member: {member.name}")
            if member.isdir():
                path.mkdir(parents=True, exist_ok=True)
                continue
            content = member
            if member.name == f"{SOURCE_ROOT}/crates/resvg/README.md" and member.issym():
                if member.linkname != "../../README.md":
                    raise ValueError("Unexpected resvg README symlink")
                content = archive.getmember(f"{SOURCE_ROOT}/README.md")
            if not content.isfile():
                raise ValueError(f"Unsupported resvg archive member: {member.name}")
            path.parent.mkdir(parents=True, exist_ok=True)
            with archive.extractfile(content) as source, path.open("wb") as output:
                shutil.copyfileobj(source, output)
    return destination / SOURCE_ROOT


def check_graph(graph, notices):
    actual = set()
    for row in graph.splitlines():
        match = PACKAGE.fullmatch(row)
        if not match:
            raise ValueError(f"Unrecognized resvg dependency: {row}")
        actual.add(match.groups())
    documented = set(re.findall(r"^([\w-]+) ([\d.]+) \| (.+)$", notices.read_text(encoding="utf-8"), re.M))
    if actual != documented:
        raise ValueError("The resvg dependency graph differs from its bundled notices")
    return len(actual)


def build(args):
    if sha256(args.archive) != SOURCE_SHA256:
        raise ValueError("resvg 0.50.0 source archive checksum mismatch")
    cargo_version = check_toolchain(args.cargo, args.rustc)
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "include").mkdir(exist_ok=True)
    env = os.environ.copy()
    for key in ("RUSTC_WRAPPER", "RUSTC_WORKSPACE_WRAPPER", "CARGO_ENCODED_RUSTFLAGS",
                "CARGO_BUILD_RUSTC", "CARGO_BUILD_RUSTC_WRAPPER", "CARGO_BUILD_RUSTC_WORKSPACE_WRAPPER",
                "CARGO_BUILD_RUSTFLAGS", "CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS",
                "GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE"):
        env.pop(key, None)
    env.update(
        CARGO_HOME=str(args.output / "cargo-home"),
        CARGO_TARGET_DIR=str(args.output / "target"),
        CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER=str(args.linker),
        RUSTC=str(args.rustc),
        RUSTFLAGS="-C target-feature=+crt-static",
    )
    options = ["--locked", "--offline", "--target", TARGET, "-p", "resvg-capi",
               "--no-default-features", "--features", FEATURES]
    with tempfile.TemporaryDirectory(prefix="source-", dir=args.output) as directory:
        src = extract_source(args.archive, Path(directory).resolve())
        env["GIT_CEILING_DIRECTORIES"] = str(src.parent)
        subprocess.run([args.git, "apply", *args.patches], cwd=src, env=env, check=True)
        graph = capture([args.cargo, "tree", *options, "-e", "normal,build",
                         "--prefix", "none", "--format", "{p}|{l}"], cwd=src, env=env)
        dependencies = check_graph(graph, args.notices)
        subprocess.run([args.cargo, "rustc", *options, "--profile", "production",
                        "--lib", "--", "--print", "native-static-libs"], cwd=src, env=env, check=True)
        library = args.output / "resvg.lib"
        shutil.copyfile(args.output / "target" / TARGET / "production" / "resvg.lib", library)
        shutil.copyfile(src / "crates/c-api/resvg.h", args.output / "include" / "resvg.h")
    receipt = dict(source_sha256=SOURCE_SHA256, cargo=cargo_version, rust_commit=RUST_COMMIT,
                   target=TARGET, features=FEATURES.split(","), dependencies=dependencies,
                   patches={patch.name: sha256(patch) for patch in args.patches},
                   library_sha256=sha256(library))
    (args.output / "resvg-build.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("archive", "output", "notices", "cargo", "rustc", "linker", "git"):
        parser.add_argument("--" + name, type=lambda value: Path(value).resolve(), required=True)
    parser.add_argument("patches", type=lambda value: Path(value).resolve(), nargs=2)
    try:
        build(parser.parse_args())
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"resvg build: {error}\n")
