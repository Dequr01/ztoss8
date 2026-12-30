// m4host.dll: dwmhost.dll (see there) that also starts C:\t\m4client.exe and shows the visual that one shares: M4.
// Used like dwmhost.dll, with HOST=m4host.dll for work/tools/gfx/dwm.sh.
// link: dcomp.dll dwmcore.dll minuser.dll kernelbase.dll ntdll.dll
#define WITH_CLIENT 1
#include "dwmhost.c"
