# Waydroid & Android APK Status on Galaxy S8 (dreamlte)

## Diagnostics & Status
1. **Pre-requisites:**
   - Kernel config has `CONFIG_ANDROID_BINDER_IPC=y`, `CONFIG_ANDROID_BINDERFS=y`, `CONFIG_PSI=y`, `CONFIG_MEMFD_CREATE=y`.
   - `/dev/binderfs/` is mounted and operational (`binder`, `hwbinder`, `vndbinder`).
2. **Issue Encountered in `ztos-waydroid-images`:**
   - At 100% download of the 870MB system image, `curl` had saved directly to the target name rather than `.part`, causing a `FileNotFoundError` when checking the `.part` suffix.
   - **Fix Applied:** Patched `/usr/lib/ztos/ztos-waydroid-images` on device to match the actual curl download target and verify SHA256 reliably.
3. **Download Acceleration:**
   - Because USB gadget RNDIS internet throughput is ~300-400 KB/s, both `system.zip` (870 MB) and `vendor.zip` (140 MB) are downloading via the host workstation (`task-948`) at full broadband speed directly into `/home/defey/work/ztos-s8/waydroid_cache/`.
   - Once verified against pinned SHA256 hashes:
     - System SHA256: `5fb8179ed4455f45919c5a2bfbfdd1591619295994ad321217f03bb1dcfc53a7`
     - Vendor SHA256: `20a49c11961a5ac7295320f578764eeab3c982b217f1bfde7473adfc22e747ae`
   - They will be SCP'd directly over high-speed USB (~25-30 MB/s) into `/var/cache/ztos-waydroid/` on the device and unpacked into `/usr/share/waydroid-extra/images/`.
