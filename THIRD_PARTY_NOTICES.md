# Third-party notices

Aldibas's own code and documentation, to the extent Aldibas holds the relevant rights, are licensed under the [Apache License, Version 2.0](LICENSE). The copyright notice is `Copyright (c) 2026 Aldibas Project (Kenichiro Tanaka)`. See [LICENSING.md](LICENSING.md) for scope and ownership information. Third-party components retain their respective licenses; this notice does not relicense them. The original findings are preserved in the [license audit](analysis/licenses/README.md); implementation and verification of the distribution notices are recorded in the [viewer report](analysis/license-viewer/README.md).

## Acknowledgement of Dibas / Dibas32

Aldibas gratefully acknowledges **ねたろ**, the author of Dibas / Dibas32, for the original image editor whose usability and tool design inspired this project. The author's name is taken from section 9 of the bundled Dibas/Dibas32 v1.04 README. See [ACKNOWLEDGEMENTS.md](ACKNOWLEDGEMENTS.md). This acknowledgement does not imply participation, supervision or endorsement, and does not relicense Dibas under Aldibas's license. The corresponding attribution is included in [NOTICE](NOTICE); applicable retention follows section 4(d) of Apache-2.0, including its scope and permitted locations. The NOTICE does not add license conditions.

## Independent JPEG Group JPEG 9f

Aldibas statically links the encoding portion of IJG JPEG 9f. **this software is based in part on the work of the Independent JPEG Group**.

The original `jpeg-9f/README`, including the 1991–2024 copyright of Thomas G. Lane and Guido Vollbeding and its LEGAL ISSUES section, is preserved without changes as `src/vendor/IJG-README.txt` and executable resource 314. The original source archive `src/vendor/jpegsrc.v9f.tar.gz` retains the README and source notices; its SHA-512 is checked by CMake. No upstream source changes are made; CMake supplies the build configuration header. This is IJG JPEG, not libjpeg-turbo. Attribution does not imply endorsement by the IJG authors.

## libwebp 1.6.0

Aldibas statically links libwebp 1.6.0 for WebP image decoding, encoding, and container metadata. The upstream source archive is `src/vendor/libwebp-v1.6.0.tar.gz`; CMake verifies its SHA-512 before extracting it. The upstream license and patent grant are included as `src/vendor/LIBWEBP-COPYING.txt` and `src/vendor/LIBWEBP-PATENTS.txt`.

The library is built without command-line tools or shared libraries. WebP code is called only when a WebP file is opened or saved. The COPYING and PATENTS texts are also embedded in the executable as RCDATA resources 301 and 302 so the portable single-file distribution carries the notices.

## libavif 1.4.2 and dav1d 1.5.4

Aldibas statically links the decoder-only dav1d backend through libavif. No AV1 encoder, CLI applications, external codec DLL, or Microsoft Store extension is distributed or required. Decoder objects are created only on AVIF input. Upstream sources are unmodified and fixed by SHA-512 in `src/cmake/AvifCodec.cmake`:

- [libavif v1.4.2](https://github.com/AOMediaCodec/libavif/tree/v1.4.2): `src/vendor/libavif-v1.4.2.tar.gz`, BSD-2-Clause, notice `LIBAVIF-LICENSE.txt` (RCDATA 303).
- [dav1d 1.5.4](https://github.com/videolan/dav1d/tree/1.5.4): `src/vendor/dav1d-1.5.4.tar.gz`, BSD-2-Clause, notice `DAV1D-COPYING.txt` (304). Its `src/ext/x86/x86inc.asm` has the additional permissive notice in `DAV1D-X86INC-LICENSE.txt` (305).
- libavif's bundled fallback scaling code under `third_party/libyuv` retains the LibYuv copyright and BSD license. The [official LICENSE](https://chromium.googlesource.com/libyuv/libyuv/+/644251f252a84bf8ce91ff0aca86a9b16b069ab8/LICENSE), [PATENTS](https://chromium.googlesource.com/libyuv/libyuv/+/644251f252a84bf8ce91ff0aca86a9b16b069ab8/PATENTS) and [AUTHORS](https://chromium.googlesource.com/libyuv/libyuv/+/644251f252a84bf8ce91ff0aca86a9b16b069ab8/AUTHORS) were obtained from the libyuv revision pinned by libavif's `LocalLibyuv.cmake`. They are stored as `LIBYUV-LICENSE.txt`, `LIBYUV-PATENTS.txt`, `LIBYUV-AUTHORS.txt` (306–308). The separate full libyuv conversion library is disabled.

All six notice files are in `src/vendor` and embedded unchanged in the portable executable. Upstream fixture images are read from the source archive for developer tests; they are not embedded in the application.

### AV1 patent notice

The complete `doc/PATENTS` supplied with dav1d 1.5.4 (Alliance for Open Media Patent License 1.0) is preserved unchanged as `src/vendor/DAV1D-PATENTS.txt` and executable resource 315. dav1d's README directs implementers to this text and states that the decoder itself gives no special rights on AV1 patents. The patent license, including its availability, notice and termination conditions, is separate from the BSD copyright licenses. Including the text is not a representation that all third-party patent rights or the distributor's patent obligations have been cleared.

### Additional source-file notices

`src/vendor/SOURCE-COPYRIGHTS.txt` (resource 316) preserves leading copyright and license comments from the bundled core source/header trees of libwebp (including SharpYUV), libavif (including its libyuv subset) and dav1d. It includes the notices of Two Orioles, LLC, Niklas Haas, Brad Hards and other individual source-file holders. The complete upstream license texts above remain included. The fixed archives and a deterministic generator are checked at configure time; individual headers and upstream license files are not rewritten.

This collection conservatively includes CPU variants and core files that may not be linked in this x64 build. File provenance does not imply that all listed code or optional external codecs are used. The collection supplements, and does not replace, the upstream licenses or the individual notices retained in source distributions.

## resvg 0.50.0 and Rust standard library 1.85.1 (extended SVG configuration)

The extended SVG configuration statically links resvg 0.50.0 and builds the C API for `x86_64-pc-windows-msvc` with `text,system-fonts` and default features disabled. It applies Aldibas patches for drop-shadow processing and worker diagnostics. The dependency notice includes license texts, authorship, and source-file notices for the locked dependency graph, including build-only crates conservatively. Apache-2.0 is used where offered as an alternative. Additional Unicode-3.0 terms are retained. Windows fonts are used from the local system. No font files from the resvg test suite are included.

The executable built with extended SVG support embeds `src/vendor/RESVG-NOTICES.txt` and `src/vendor/RUST-STD-NOTICES.txt` as resources 317 and 318, with identical companion copies under `licenses`. These notices apply to this configuration. [resvg release archive](https://github.com/linebender/resvg/releases/tag/v0.50.0) · [Rust 1.85.1 copyright and notices](https://github.com/rust-lang/rust/blob/1.85.1/COPYRIGHT).

## Access to notices

The Help menu's **ライセンス・謝辞…** dialog provides the full text of the 16 documents listed in `src/legal/documents.json`, plus the two documents in `src/legal/documents-resvg.json` when resvg is linked. **この文書をコピー** copies the current document with its title. **全てコピー** copies all documents with headings in manifest order, as Unicode text. Copies of the same source documents are included in the `licenses` companion directory. The executable reads embedded resources and does not require that directory or a network connection to display the notices. Historical MIT material is not part of the current document catalog.

## Build-only Meson 1.9.2

The fixed [Meson 1.9.2](https://github.com/mesonbuild/meson/tree/1.9.2) source archive `src/vendor/meson-1.9.2.tar.gz` includes its Apache-2.0 `COPYING`. CMake checks its SHA-512 and uses its Python modules to build dav1d with MSVC, Ninja and NASM. Meson is neither linked into nor required to run Aldibas. Configuration and builds use local archives and disable dependency downloads. Python 3.10 or later, Ninja and NASM are build prerequisites.
