#!/bin/sh
# Adapted for Galaxy S8 SAR layout (/mnt/system/system + /mnt/system/system/vendor)
set -e
R=${R:-/opt/shub/root}
HERE=$(dirname "$0")
SYS=/mnt/system/system
V=$SYS/vendor
[ -x "$V/bin/hw/lhd" ] || { echo "missing $V/bin/hw/lhd" >&2; exit 1; }
[ -x "$SYS/bin/bootstrap/linker64" ] || { echo "missing $SYS/bin/bootstrap/linker64" >&2; exit 1; }

mkdir -p $R/system/bin $R/system/lib64 $R/vendor/bin $R/vendor/lib64 \
	$R/vendor/etc $R/proc $R/dev $R/shub $R/data/vendor/gps $R/data/gps \
	$R/sys/devices/platform/bbd.0 $R/sys/bbd $R/sys/class/rfkill $R/efs/sec_efs
cp -f $V/bin/hw/lhd $R/vendor/bin/
cp -f $SYS/bin/bootstrap/linker64 $R/system/bin/
for l in libc.so libdl.so libm.so libdl_android.so; do
	cp -f $SYS/lib64/bootstrap/$l $R/system/lib64/
done
cp -f $SYS/lib64/ld-android.so $SYS/lib64/liblog.so $R/system/lib64/
cp -f $V/lib64/libc++.so $R/vendor/lib64/
cp -f $HERE/stubs/libhardware_legacy.so $HERE/stubs/libutils.so $R/vendor/lib64/
cp -f $HERE/lhd.conf $R/vendor/etc/lhd.conf
: > $R/sys/devices/platform/bbd.0/debug
: > $R/sys/devices/platform/bbd.0/DEV
echo 0 > $R/sys/bbd/ssp_reset_count
echo "lhd chroot ready in $R"
