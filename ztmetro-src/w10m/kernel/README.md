# The kernel

A user-mode NT kernel for one Windows: 10 Mobile, build 10.0.15254, ARM64. It loads Windows' programs into Linux processes and
answers their system calls. [docs/architecture.md](../docs/architecture.md) describes it.

This is a **modified version of [PocketNT](https://github.com/everettjf/PocketNT)** by Everett, a kernel for Windows 11 on ARM64. It
was taken at commit `757a4b8bf4e1` of 25 December 2026 and has been changed since 26 December 2026: the structures and system calls of
build 15254, the phone's windows, input and DirectComposition, protected processes, file rights, ARM32 programs, and the drivers for
sound, camera and Wi-Fi. The desktop's shell and the support for Windows 11 were left out. Both are under the
[GNU GPL, version 3](../LICENSE).

| Folder | What |
| --- | --- |
| `src/nt` | memory, objects, files, registry, processes, ALPC, tokens, plug and play |
| `src/win32k`, `src/dcomp` | windows, input, graphics; DirectComposition |
| `src/wow`, `third_party/dynarmic` | ARM32 programs |
| `driver` | what is loaded into Windows' processes (graphics, speaker, camera, Wi-Fi, 32-bit forwarders), and `gpu`, the process with the phone's Vulkan driver |
| `setup` | PocketNT's installer; not part of the app |
| `tests` | small Windows programs with the output that they must have; they need a drive and an Android device |
| `tools` | reading symbols, system calls and logs |

`scripts/build.sh` builds `pocketnt` and `pntgpu` with the Android NDK into `work/build/kernel`.
