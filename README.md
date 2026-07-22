# lvgl-html-ui

**HTML/CSS/JS renderer for LVGL — [litehtml](https://github.com/litehtml/litehtml) (parsing) + [MQuickJS](https://github.com/bellard/mquickjs) (scripting) + NanoVG (GPU draw).**

Drop-in `lv_html` widget that lets you describe an embedded UI in familiar HTML/CSS, run JavaScript with a tiny built-in interpreter, and get everything rendered through LVGL's GPU-accelerated NanoVG path.

Built and tested on:
- **AllWinner H3** (OrangePi PC) — Cortex-A7 @ 1.2 GHz × 4, Mali-400 MP2, 1 GB DDR3, Wayland/Weston DRM
- **WSL2 host** x86_64 — Wayland via WSLg's weston 9.0 RDP backend

---

## Features

- ✅ Load HTML/CSS/JS from external files at runtime (`assets/sample.html`, `assets/app.js`) — no recompile needed for content changes
- ✅ `<button>` click → litehtml DOM event → MQuickJS callback (e.g. `on_button_click()`)
- ✅ ESC key and a red "✕" close button both quit cleanly
- ✅ Live DOM update via deferred `lv_html_set_text` (rebuilds the document without crashing the litehtml call stack)
- ✅ Wayland EGL window through LVGL's native driver, no SDL/X11 dependency
- ✅ Anti-aliased vector shapes, gradients, rounded corners — all on GPU

---

## Screenshot

```
┌──────────────────────────────────────────────────────────┐
│                                            [X]           │
│  Hello from litehtml + LVGL (NanoVG)                     │
│  ┌────────────────────────────────────────────────────┐  │
│  │ This UI is rendered by litehtml and drawn through  │  │
│  │ LVGL's NanoVG GPU backend on the AllWinner H3      │  │
│  │ Mali-400 GPU.                                      │  │
│  │  • Vector shapes: anti-aliased                     │  │
│  │  • Gradients: GPU                                  │  │
│  │  • JavaScript: MQuickJS                            │  │
│  │ [ Click me ]                                       │  │
│  │ Pressed 3 time(s). Press ESC or close the window.  │  │
│  └────────────────────────────────────────────────────┘  │
│                                                          │
└──────────────────────────────────────────────────────────┘
```

---

## Repository layout

```
html-ui/
├── CMakeLists.txt              Build entry point
├── lv_conf.h                   LVGL config (NanoVG + Wayland + EGL + LOG)
├── armhf-opi.cmake             Bootlin gcc 9.3 + OrangePi sysroot toolchain
├── arm-linux-gnueabihf.cmake   Legacy system-gcc toolchain (deprecated)
├── assets/
│   ├── sample.html             Demo HTML (title, card, list, button, counter)
│   └── app.js                   Demo JS (on_button_click, timer demo)
└── src/
    ├── main.cpp                Entry: wayland window + asset loading + main loop
    ├── lv_html.{h,cpp}         LVGL widget wrapping the litehtml document
    └── lvgl_html_container.{h,cpp}   Bridge: litehtml callbacks → LVGL draw API
```

---

## Architecture

```
┌─────────────────────────────────────────────────────────┐
│  main()                                                  │
│   ├─ LVGL + lv_wayland_window_create (800×480)          │
│   ├─ MQuickJS loads assets/app.js                        │
│   ├─ lv_html_create + lv_html_set_text(sample.html)      │
│   └─ Main loop: lv_timer_handler + flush_pending_rebuild│
└──────────┬───────────────────────────────┬─────────────┘
           │                               │
   ┌───────▼────────┐              ┌───────▼────────┐
   │ lv_html widget  │              │ MQuickJS VM    │
   │  on_click ──────┼──────────────►  on_button_   │
   │  mouse_down/up  │              │  click()       │
   └───────┬────────┘              └────────────────┘
           │ draw_text / draw_rect / draw_borders / …
   ┌───────▼────────┐
   │  LVGL draw API  │
   └───────┬────────┘
           │
   ┌───────▼────────┐
   │ NanoVG backend │
   │ → OpenGL ES 2  │
   │ → Mali-400     │
   └────────────────┘
```

---

## Build

### 1. Native build (x86_64, WSL/Linux host)

```bash
# Dependencies (apt)
sudo apt install gcc g++ cmake pkg-config \
  libwayland-dev libegl1-mesa-dev libgles2-mesa-dev \
  libgbm-dev libdrm-dev libxkbcommon-dev

# Build litehtml and MQuickJS as static libs first
git clone https://github.com/litehtml/litehtml.git  work/litehtml
git clone https://github.com/bellard/mquickjs.git    work/mquickjs
( cd work/litehtml && mkdir build-native && cd build-native && cmake .. && make -j$(nproc) )
( cd work/mquickjs && make CONFIG_SMALL=y mquickjs.o dtoa.o libm.o cutils.o mqjs_embed.o && \
  ar rcs libmquickjs.a mquickjs.o mqjs_embed.o dtoa.o libm.o cutils.o )

# Build html-ui
mkdir build-native && cd build-native
cmake .. -DLITEHTML_LIB=$(pwd)/../../work/litehtml/build-native/liblitehtml.a \
         -DGUMBO_LIB=$(pwd)/../../work/litehtml/build-native/src/gumbo/libgumbo.a \
         -DMQJS_LIB=$(pwd)/../../work/mquickjs/libmquickjs.a \
         -DCONFIG_LV_USE_WAYLAND=ON -DCONFIG_LV_WAYLAND_USE_EGL=ON \
         -DCONFIG_LV_USE_PRIVATE_API=ON
make -j$(nproc)
```

### 2. Cross-compile for OrangePi (armv7l, glibc 2.31)

```bash
# Get the Bootlin toolchain (gcc 9.3, glibc 2.31 — matches Ubuntu 20.04 on the board)
mkdir -p ~/xtools && cd ~/xtools
wget https://toolchains.bootlin.com/downloads/releases/toolchains/armv7-eabihf/tarballs/armv7-eabihf--glibc--stable-2020.08-1.tar.bz2
tar xf armv7-eabihf--glibc--stable-2020.08-1.tar.bz2

# Pull the board's sysroot
mkdir -p opi-sysroot
OPI=orangepi@192.168.10.140   # adjust to your board
rsync -aL $OPI:/usr/include           opi-sysroot/usr/
rsync -aL $OPI:/usr/lib/arm-linux-gnueabihf opi-sysroot/usr/lib/
rsync -aL $OPI:/lib/arm-linux-gnueabihf     opi-sysroot/lib/

# Pre-stage Wayland 1.18 protocol files (host's wayland-scanner 1.24 is too new)
mkdir -p build-cross-armhf/lvgl/wayland-protocols
cp ~/xtools/wl-proto/wayland_xdg_shell.{h,c} build-cross-armhf/lvgl/wayland-protocols/

# Rebuild litehtml + mquickjs with the cross toolchain
( cd work/litehtml && rm -rf build-armhf && cmake -B build-armhf \
    -DCMAKE_TOOLCHAIN_FILE=$(pwd)/../html-ui/armhf-opi.cmake \
    -DLITEHTML_BUILD_TESTING=OFF && cmake --build build-armhf -j$(nproc) )

# mquickjs (manual, see "Build mquickjs" below)

# Build html-ui
mkdir build-cross-armhf && cd build-cross-armhf
cmake .. -DCMAKE_TOOLCHAIN_FILE=../armhf-opi.cmake \
         -DCONFIG_LV_USE_WAYLAND=ON -DCONFIG_LV_WAYLAND_USE_EGL=ON \
         -DCONFIG_LV_USE_PRIVATE_API=ON
make -j$(nproc)
```

### 3. Build mquickjs (cross)

```bash
cd work/mquickjs
# Host build to generate mqjs_stdlib / mqjs_stdlib.h
make CONFIG_SMALL=y mqjs_stdlib.h mquickjs_atom.h
# Cross-compile object files with Bootlin gcc + sysroot
make CONFIG_ARM32=y CONFIG_SMALL=y \
     CROSS_PREFIX=$HOME/xtools/armv7-eabihf--glibc--stable-2020.08-1/bin/arm-buildroot-linux-gnueabihf- \
     CC="$HOME/xtools/armv7-eabihf--glibc--stable-2020.08-1/bin/arm-buildroot-linux-gnueabihf-gcc \
         --sysroot=$HOME/xtools/opi-sysroot \
         -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard \
         -B$HOME/xtools/opi-sysroot/usr/lib/arm-linux-gnueabihf \
         -isystem $HOME/xtools/opi-sysroot/usr/include/arm-linux-gnueabihf" \
     mquickjs.o dtoa.o libm.o cutils.o mqjs_embed.o
# Archive
$HOME/xtools/armv7-eabihf--glibc--stable-2020.08-1/bin/arm-buildroot-linux-gnueabihf-ar \
  rcs libmquickjs.a mquickjs.o mqjs_embed.o dtoa.o libm.o cutils.o
```

---

## Run

```bash
# On x86_64 host (Wayland session required, e.g. WSLg or X11+Weston)
./html_ui

# On OrangePi (assuming weston runs at /run/user/0/wayland-0)
WAYLAND_DISPLAY=wayland-0 XDG_RUNTIME_DIR=/run/user/0 ./html_ui_v3
```

Window is **800×480** with title "litehtml + LVGL (NanoVG)".

| Action | Effect |
|---|---|
| Click "Click me" | Increments `<span id="count">` on screen + calls JS `on_button_click()` |
| Press **ESC** | Quits cleanly |
| Click the red **✕** | Quits cleanly |

---

## Configuration (CMake variables)

| Var | Default | Notes |
|---|---|---|
| `LVGL_DIR` | `../lvgl` | LVGL v9 source tree |
| `LITEHTML_DIR` | `../litehtml` | litehtml source tree |
| `MQJS_DIR` | `../mquickjs` | MQuickJS source tree |
| `LITEHTML_LIB` | `${LITEHTML_DIR}/build-armhf/liblitehtml.a` | Override to `build-native/liblitehtml.a` for x86 |
| `GUMBO_LIB` | `${LITEHTML_DIR}/build-armhf/src/gumbo/libgumbo.a` | Same |
| `MQJS_LIB` | `${MQJS_DIR}/libmquickjs.a` | |
| `CONFIG_LV_USE_WAYLAND` | `ON` | Need Wayland backend |
| `CONFIG_LV_WAYLAND_USE_EGL` | `ON` | EGL inside Wayland |
| `CONFIG_LV_USE_PRIVATE_API` | `ON` | Needed for `lv_text_get_width` |

---

## Adding your own UI

Drop `assets/sample.html` and `assets/app.js`, replace with your content. The binary loads them on every start — no recompile.

HTML restrictions (litehtml):
- Standard HTML5 + CSS 2.1 + most CSS3 (gradients, border-radius, transforms work; flex/grid partial)
- No `<img src="...">` remote loading — use base64 inline `data:` URIs
- No external `<script>` or `<link>` — embed `<style>` and `<script>` inline

JS restrictions (MQuickJS):
- ~256 KB heap, ~10 KB ROM
- No `eval`, no closures across boundaries (limited `this`)
- No DOM API surface (no `document.getElementById`) — DOM manipulation must go through C++ side via `lv_html_set_text`

---

## Known issues & pitfalls

| Symptom | Cause | Fix |
|---|---|---|
| `<button>` ignores CSS `width/height` | `<button>` is inline by default | Add `display: inline-block` |
| Glyph shows as tofu / stretches layout | Char not in Montserrat (Latin only) | Use ASCII or embed custom font |
| Crash on click when modifying DOM | Calling `lv_html_set_text` inside litehtml callback corrupts the walk | Set a `g_html_dirty` flag; rebuild from main loop |
| `GLIBC_X.Y not found` on the board | Host toolchain produces newer-glibc binaries | Use Bootlin gcc 9.3 + board sysroot (see Cross build) |
| ESC doesn't quit | Wayland keyboard indev not bound to a group | `lv_indev_set_group(kb, g)` after `lv_group_create` |

---

## License

MIT — see [LICENSE](LICENSE).