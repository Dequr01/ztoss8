#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC_DIR="$REPO_ROOT/ztmetro-src"
S8_HOST="${S8_HOST:-zerone@192.168.100.99}"
SYSROOT="${SYSROOT:-$HOME/.cache/ztos-s8-sysroot}"
BUILD_DIR="${BUILD_DIR:-$HOME/.cache/ztos-s8-build}"
SSH_OPTS="${SSH_OPTS:--o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new}"

usage() {
	echo "Usage: $0 {sync-sysroot|build [targets...]|deploy [targets...]}" >&2
	exit 1
}

fix_abs_symlinks() {
	local root="$1"
	python3 - "$root" <<'PY'
import os, sys

root = os.path.abspath(sys.argv[1])
lib_dir = os.path.join(root, "usr", "lib")
fixed = 0
for dirpath, dirnames, filenames in os.walk(lib_dir):
    for name in filenames + dirnames:
        path = os.path.join(dirpath, name)
        if not os.path.islink(path):
            continue
        target = os.readlink(path)
        if not target.startswith("/"):
            continue
        # Only rewrite links whose target lies inside the sysroot (or /lib -> /usr/lib)
        rel_target = target.lstrip("/")
        if rel_target.startswith("lib/"):
            rel_target = "usr/" + rel_target
        abs_in_root = os.path.join(root, rel_target)
        if os.path.lexists(abs_in_root):
            new_target = os.path.relpath(abs_in_root, os.path.dirname(path))
            os.unlink(path)
            os.symlink(new_target, path)
            fixed += 1
print(f"Rewrote {fixed} absolute symlinks inside {lib_dir}")
PY
}

rewrite_ld_scripts() {
	local root="$1"
	# Rewrite GNU ld scripts (e.g. libc.so, libpthread.so, libm.so) so absolute
	# paths like /usr/lib/libc.so.6 resolve relative to --sysroot or stay valid.
	# lld handles =/usr/lib/... inside --sysroot cleanly; prefix bare /usr/lib or /lib.
	python3 - "$root" <<'PY'
import os, re, sys

root = os.path.abspath(sys.argv[1])
lib_dir = os.path.join(root, "usr", "lib")
patched = 0
pat = re.compile(r'(?<![=\w/.-])(/(?:usr/)?lib[^\s\),;]*)')
for name in os.listdir(lib_dir):
    if not name.endswith(".so"):
        continue
    path = os.path.join(lib_dir, name)
    if os.path.islink(path) or not os.path.isfile(path):
        continue
    try:
        if os.path.getsize(path) > 4096:
            continue
        with open(path, "rb") as f:
            raw = f.read()
        if raw.startswith(b"\x7fELF") or b"GROUP" not in raw and b"INPUT" not in raw:
            continue
        text = raw.decode("utf-8", errors="ignore")
        if "GNU ld script" not in text:
            continue
        new_text = pat.sub(r'=\1', text)
        if new_text != text:
            with open(path, "w", encoding="utf-8") as f:
                f.write(new_text)
            patched += 1
    except OSError:
        pass
print(f"Patched {patched} GNU ld scripts inside {lib_dir}")
PY
}

cmd_sync_sysroot() {
	echo "Syncing ARM64 sysroot from $S8_HOST into $SYSROOT ..."
	mkdir -p "$SYSROOT/usr/bin" "$SYSROOT/usr/share" "$SYSROOT/usr/local" "$SYSROOT/host-bin"
	# Arch merged-/usr symlink
	ln -sfn usr/lib "$SYSROOT/lib"

	rsync -az --delete -e "ssh $SSH_OPTS" \
		"$S8_HOST:/usr/include/" "$SYSROOT/usr/include/"
	rsync -az --delete -e "ssh $SSH_OPTS" \
		"$S8_HOST:/usr/local/include/" "$SYSROOT/usr/local/include/"
	rsync -az --delete -e "ssh $SSH_OPTS" \
		"$S8_HOST:/usr/local/lib/" "$SYSROOT/usr/local/lib/"
	rsync -az --delete -e "ssh $SSH_OPTS" \
		"$S8_HOST:/usr/share/wayland-protocols/" "$SYSROOT/usr/share/wayland-protocols/"
	rsync -az --delete -e "ssh $SSH_OPTS" \
		"$S8_HOST:/usr/share/pkgconfig/" "$SYSROOT/usr/share/pkgconfig/"
	rsync -az -e "ssh $SSH_OPTS" \
		"$S8_HOST:/usr/bin/wayland-scanner" "$SYSROOT/usr/bin/wayland-scanner"

	rsync -az --delete -e "ssh $SSH_OPTS" \
		--exclude='/modules' \
		--exclude='/firmware' \
		--exclude='/python*' \
		--exclude='/jvm' \
		--exclude='/chromium*' \
		--exclude='/brave*' \
		--exclude='/rustlib' \
		--exclude='/locale' \
		--exclude='/node_modules' \
		--exclude='/waydroid*' \
		--exclude='/udev' \
		--exclude='/systemd/system' \
		--exclude='/debug' \
		--exclude='/go*' \
		--exclude='/dbus-daemon-launch-helper' \
		--exclude='/ssh/ssh-keysign' \
		--exclude='/utempter/' \
		--exclude='/polkit-1/polkit-agent-helper-1' \
		"$S8_HOST:/usr/lib/" "$SYSROOT/usr/lib/" || {
		rc=$?
		[ "$rc" -eq 23 ] || exit "$rc"
		echo "Warning: rsync exited with code 23 (some unreadable non-library files skipped)" >&2
	}

	fix_abs_symlinks "$SYSROOT"
	rewrite_ld_scripts "$SYSROOT"

	cat > "$SYSROOT/host-bin/wayland-scanner" <<EOF
#!/bin/sh
exec qemu-aarch64-static -L "$SYSROOT" "$SYSROOT/usr/bin/wayland-scanner" "\$@"
EOF
	chmod +x "$SYSROOT/host-bin/wayland-scanner"

	echo "Sysroot ready:"
	du -sh "$SYSROOT"
}

cmd_build() {
	local targets=("$@")
	if [ ${#targets[@]} -eq 0 ]; then
		targets=("ztmetro")
	fi
	if [ ! -d "$SYSROOT/usr/include" ] || [ ! -d "$SYSROOT/usr/lib" ]; then
		echo "Sysroot missing at $SYSROOT — run '$0 sync-sysroot' first." >&2
		exit 1
	fi

	mkdir -p "$BUILD_DIR"
	rsync -a --delete \
		--exclude='obj/' \
		--exclude='/ztmetro' \
		--exclude='/ztmetro.c.bak' \
		--exclude='w10m/' \
		"$SRC_DIR/" "$BUILD_DIR/"

	local cc="clang --target=aarch64-unknown-linux-gnu --sysroot=$SYSROOT -fuse-ld=lld -Wno-unused-command-line-argument"
	local ncpu
	ncpu="$(nproc)"

	env \
		PATH="$SYSROOT/host-bin:$PATH" \
		PKG_CONFIG_DIR="" \
		PKG_CONFIG_LIBDIR="$SYSROOT/usr/lib/pkgconfig:$SYSROOT/usr/share/pkgconfig:$SYSROOT/usr/local/lib/pkgconfig" \
		PKG_CONFIG_SYSROOT_DIR="$SYSROOT" \
		make -C "$BUILD_DIR" -j"$ncpu" CROSS_COMPILE=1 CC="$cc" "${targets[@]}"

	for t in "${targets[@]}"; do
		if [ -f "$BUILD_DIR/$t" ]; then
			local info
			info="$(file "$BUILD_DIR/$t")"
			echo "$info"
			case "$info" in
				*"ARM aarch64"*) ;;
				*) echo "ERROR: $BUILD_DIR/$t is not ARM aarch64!" >&2; exit 1 ;;
			esac
		fi
	done
}

cmd_deploy() {
	local targets=("$@")
	if [ ${#targets[@]} -eq 0 ]; then
		targets=("ztmetro")
	fi
	cmd_build "${targets[@]}"

	local restart_greetd=0
	for t in "${targets[@]}"; do
		local bin="$BUILD_DIR/$t"
		local name
		name="$(basename "$t")"
		if [ ! -f "$bin" ]; then
			echo "ERROR: built binary not found: $bin" >&2
			exit 1
		fi
		echo "Deploying $name to $S8_HOST:/usr/local/bin/$name ..."
		scp $SSH_OPTS "$bin" "$S8_HOST:/tmp/.s8-cross-$name"
		if [ "${S8_USE_ASKPASS:-0}" = "1" ] && [ -n "${S8_SUDO_PASS:-}" ]; then
			ssh $SSH_OPTS "$S8_HOST" "printf '%s\n' '$S8_SUDO_PASS' | sudo -S install -Dm755 '/tmp/.s8-cross-$name' '/usr/local/bin/$name' && rm -f '/tmp/.s8-cross-$name'"
		else
			ssh $SSH_OPTS "$S8_HOST" "sudo install -Dm755 '/tmp/.s8-cross-$name' '/usr/local/bin/$name' && rm -f '/tmp/.s8-cross-$name'"
		fi
		if [ "$name" = "ztmetro" ]; then
			restart_greetd=1
		fi
	done

	if [ "$restart_greetd" -eq 1 ]; then
		echo "Restarting greetd on $S8_HOST ..."
		if [ "${S8_USE_ASKPASS:-0}" = "1" ] && [ -n "${S8_SUDO_PASS:-}" ]; then
			ssh $SSH_OPTS "$S8_HOST" "printf '%s\n' '$S8_SUDO_PASS' | sudo -S systemctl restart greetd && sleep 2 && ps aux | grep -E '[z]tmetro' || true"
		else
			ssh $SSH_OPTS "$S8_HOST" "sudo systemctl restart greetd && sleep 2 && ps aux | grep -E '[z]tmetro' || true"
		fi
	fi
}

cmd_w10m() {
	if [ ! -d "$SYSROOT/usr/include" ] || [ ! -d "$SYSROOT/usr/lib" ]; then
		echo "Sysroot missing at $SYSROOT — run '$0 sync-sysroot' first." >&2
		exit 1
	fi
	local gcc_triple
	gcc_triple="$(ls "$SYSROOT/usr/lib/gcc")"
	local out_k="$BUILD_DIR/w10m/kernel"
	local out_h="$BUILD_DIR/w10m/host"
	mkdir -p "$out_k" "$out_h"
	cmake -S "$SRC_DIR/w10m/kernel" -B "$out_k" -G Ninja \
		-DCMAKE_SYSTEM_NAME=Linux \
		-DCMAKE_SYSTEM_PROCESSOR=aarch64 \
		-DCMAKE_C_COMPILER=clang \
		-DCMAKE_CXX_COMPILER=clang++ \
		-DCMAKE_ASM_COMPILER=clang \
		-DCMAKE_SYSROOT="$SYSROOT" \
		-DCMAKE_C_COMPILER_TARGET="$gcc_triple" \
		-DCMAKE_CXX_COMPILER_TARGET="$gcc_triple" \
		-DCMAKE_ASM_COMPILER_TARGET="$gcc_triple" \
		-DCMAKE_C_FLAGS="--gcc-toolchain=$SYSROOT/usr" \
		-DCMAKE_CXX_FLAGS="--gcc-toolchain=$SYSROOT/usr" \
		-DCMAKE_EXE_LINKER_FLAGS="-fuse-ld=lld --gcc-toolchain=$SYSROOT/usr" \
		-DCMAKE_BUILD_TYPE=Release
	cmake --build "$out_k" -j "$(nproc)"

	PKG_CONFIG_DIR="" \
	PKG_CONFIG_LIBDIR="$SYSROOT/usr/lib/pkgconfig:$SYSROOT/usr/share/pkgconfig" \
	PKG_CONFIG_SYSROOT_DIR="$SYSROOT" \
	cmake -S "$SRC_DIR/w10m/host" -B "$out_h" -G Ninja \
		-DCMAKE_SYSTEM_NAME=Linux \
		-DCMAKE_SYSTEM_PROCESSOR=aarch64 \
		-DCMAKE_CXX_COMPILER=clang++ \
		-DCMAKE_SYSROOT="$SYSROOT" \
		-DCMAKE_CXX_COMPILER_TARGET="$gcc_triple" \
		-DCMAKE_CXX_FLAGS="--gcc-toolchain=$SYSROOT/usr" \
		-DCMAKE_EXE_LINKER_FLAGS="-fuse-ld=lld --gcc-toolchain=$SYSROOT/usr" \
		-DCMAKE_BUILD_TYPE=Release
	cmake --build "$out_h" -j "$(nproc)"
	file "$out_k/pocketnt" "$out_k/pntsetup" "$out_k/pntgpu" "$out_h/ztos-w10m-host"
}

[ $# -ge 1 ] || usage
cmd="$1"
shift
case "$cmd" in
	sync-sysroot) cmd_sync_sysroot "$@" ;;
	build)        cmd_build "$@" ;;
	deploy)       cmd_deploy "$@" ;;
	w10m)         cmd_w10m "$@" ;;
	*)            usage ;;
esac
