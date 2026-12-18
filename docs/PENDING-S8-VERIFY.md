# Pending Galaxy S8 On-Device Verification (`cleanup/split-2`)

All changes on `cleanup/split-2` passed the `ztbuild` x86_64 container gates (`make ztmetro`, `0` new warnings, `nm -g` symbol check, `22/22` headless PNG `compare -metric AE == 0`). Because host container renders use `ttf-dejavu`, lack `-DHAVE_ZTOS_IAL`, and run headless `pixman`, the following items require on-device S8 verification.

## Modules / Phases Pending S8 Verification
*(Populated step-by-step as phases complete.)*
