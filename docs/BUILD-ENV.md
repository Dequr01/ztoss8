# Arch Linux Build Environment (`ztbuild`)

Persistent `x86_64` `archlinux:latest` Docker container for building and headless-rendering `ztmetro-src/` without installing packages on the host.

- **Container name**: `ztbuild`
- **Mount**: `/home/defey/work/ztos-s8` → `/work` (read-write)

> **Important**: Never run `make` directly inside `/work/ztmetro-src`. `Makefile` deletes ELF executables built for a different architecture (`./ztmetro`, `./browser/superscan`). Always copy to `/tmp/ztmetro-build` first.

## 1. Enter or Start the Container

```bash
docker start ztbuild
docker exec -it ztbuild bash
```

## 2. Clean Build (`ztmetro`)

```bash
rm -rf /tmp/ztmetro-build && cp -a /work/ztmetro-src /tmp/ztmetro-build
cd /tmp/ztmetro-build
make ztmetro 2>&1 | tee /work/docs/host-build.log
```

Export symbols:

```bash
nm -g /tmp/ztmetro-build/ztmetro > /work/docs/host-symbols.txt
```

## 3. Deterministic 22-PNG Headless Render (`--render`)

Inside `ztbuild`, `/tmp/fixed_time.so` pins `time()` to `1766000000` (`TZ=UTC`) so clock/date text never drifts across minute boundaries, and `/tmp/zt-render-home/.config/ztmetro/{config,tiles}` enables `nav_bar = on` and 8 Start tiles (`tile-0`..`tile-7`) so all `22` PNGs are emitted deterministically (`AE=0` between consecutive runs).

```bash
# One-time test harness setup inside ztbuild (already created in /tmp):
#   /tmp/fixed_time.so -> time_t time(time_t *t) { time_t v = 1766000000; if (t) *t = v; return v; }
#   /tmp/zt-render-home/.config/ztmetro/config -> nav_bar = on
#   /tmp/zt-render-home/.config/ztmetro/tiles  -> 8 tiles

rm -rf /tmp/ztmetro-render && mkdir -p /tmp/ztmetro-render
cd /tmp/ztmetro-build
HOME=/tmp/zt-render-home TZ=UTC LD_PRELOAD=/tmp/fixed_time.so \
  WLR_BACKENDS=headless WLR_RENDERER=pixman ZTMETRO_SCALE=2 \
  ./ztmetro --render /tmp/ztmetro-render
ls -1 /tmp/ztmetro-render/*.png | wc -l   # 22
```

### Environment Notes
- `wlroots0.20` (`0.20.3-1`) is installed from Arch `extra` (matches `wlroots-0.20` in `Makefile`).
- `ztos-ial` is not present (`pkg-config` skips optional `-DHAVE_ZTOS_IAL`, falling back to sysfs).
- `ttf-dejavu` provides fallback fonts (`Segoe UI` / `Selawik` are not installed in the container).
- Host renders are compared **only** against `docs/gallery/baseline-host/` using `compare -metric AE`.
