# Code of others

WinDroid as a whole is under the [GNU GPL, version 3](LICENSE). These parts come from other projects.

| Where | What | Licence |
| --- | --- | --- |
| `kernel/`, except `kernel/third_party` | a modified version of [PocketNT](https://github.com/everettjf/PocketNT) by Everett, taken at commit `757a4b8bf4e1` of 25 December 2026 and changed since 26 December 2026 for Windows 10 Mobile, build 15254 ([kernel/README.md](kernel/README.md)) | GPL-3.0 |
| `app/` | takes the protocol between app and kernel, and parts of the code for it, from PocketNT | GPL-3.0 |
| `kernel/third_party/dynarmic` | [dynarmic](https://github.com/Vita3K/dynarmic) by merryhime and others: the ARM32 front end and the ARM64 back end. Changes are marked with "PocketNT" | 0BSD ([text](kernel/third_party/dynarmic/LICENSE.txt)) |
| `…/externals/boost` | the headers of [Boost](https://www.boost.org) that dynarmic includes | [Boost Software License 1.0](licenses/BSL-1.0.txt) |
| `…/externals/fmt` | [{fmt}](https://github.com/fmtlib/fmt) by Victor Zverovich | MIT, in `include/fmt/format.h` |
| `…/externals/mcl`, `…/externals/oaknut` | [mcl](https://github.com/merryhime/mcl), [oaknut](https://github.com/merryhime/oaknut) by merryhime | [MIT](licenses/MIT-merryhime.txt) |
| `…/externals/robin-map` | [robin-map](https://github.com/Tessil/robin-map) by Thibaut Goetghebuer-Planchon | MIT, in its headers |
| `crates/w10m-pack/zlib` | the compressor of [zlib](https://zlib.net) by Jean-loup Gailly and Mark Adler | zlib ([text](crates/w10m-pack/zlib/LICENSE)) |

The Rust crates that `cargo` downloads while building are listed in each `crates/*/Cargo.lock`; `cargo metadata` shows their licences,
which are MIT, Apache-2.0, BSD, Zlib, 0BSD or Unicode-3.0. Among them is [liblzma](https://tukaani.org/xz/) (0BSD).

The [demo video](https://www.youtube.com/watch?v=oISihAvO2KA) shows a part of the article *Windows 10 Mobile* of the English
[Wikipedia](https://en.wikipedia.org/wiki/Windows_10_Mobile) (CC BY-SA 4.0), and its captions are set in Microsoft's font
[Selawik](https://github.com/microsoft/Selawik) (SIL Open Font License 1.1).

[iDroid](https://github.com/tiann/iDroid) (GPL-3.0) was the model for the guide to Android's child process limit and for the set-up of
this repository; its code is not used.
