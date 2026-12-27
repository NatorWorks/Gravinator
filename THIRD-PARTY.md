# Third-party components / Fremde Bestandteile

Gravinator itself is GPL-3.0-or-later (`LICENSE`), © 2026 Sascha Pape. Parts of the program code, the texts and the packaging scripts were created with AI assistance (Claude).
Gravinator selbst steht unter GPL-3.0-or-later (`LICENSE`), © 2026 Sascha Pape. Teile des Programmcodes, der Texte und der Paketskripte wurden mit KI-Unterstützung (Claude) erstellt.

**License texts / Lizenztexte:** `packaging/LICENSES-THIRD-PARTY.txt` (Qt, runtimes, installer, firmware) and/und `packaging/licenses/` (Linux libraries / Linux-Bibliotheken). Every package contains the texts for its parts / Jedes Paket enthält die Texte zu seinen Bestandteilen.

**Source code / Quelltexte:** `gravinator-third-party-sources-1.0.tar`, attached to / liegt bei: https://github.com/NatorWorks/Gravinator/releases/tag/v1.0

## Windows and/und Linux

| Component / Bestandteil | Version | Files / Dateien | License / Lizenz | Text |
|---|---|---|---|---|
| Clipper2 | 1.5.4 | linked into the program / im Programm enthalten | BSL-1.0 | `clipper2.txt` |
| Depth Anything V2 Small | 2024 | `models/depth.bin` (weights converted to 8 bit / Gewichte auf 8 Bit umgerechnet) | Apache-2.0 | `depth-anything-v2.txt` |

Source code / Quelltexte: `third_party/clipper2`, `src/depth.cpp`, `models/convert.py`.

## Windows

| Component / Bestandteil | Version | Files / Dateien | License / Lizenz | Text |
|---|---|---|---|---|
| Qt (qtbase, qtsvg, qtimageformats) | 6.4.2 | linked into / enthalten in `gravinator.exe` | LGPL-3.0-only or GPL-2.0/3.0; bundled parts: see text | `LICENSES-THIRD-PARTY.txt` |
| MinGW-w64 runtime | 11.0.1-3build1 | linked into / enthalten in `gravinator.exe` | MIT, ZPL-2.1 and others | `LICENSES-THIRD-PARTY.txt` |
| GCC runtime (libgcc, libstdc++) | 13.2.0 | linked into / enthalten in `gravinator.exe` | GPL-3.0-or-later WITH GCC-exception-3.1 | `LICENSES-THIRD-PARTY.txt` |
| NSIS | 3.09-4ubuntu1 | installer, `uninstall.exe` | Zlib and others | `LICENSES-THIRD-PARTY.txt` |

## Linux (.deb, .rpm, AppImage)

All libraries are separate files and can be replaced / Alle Bibliotheken sind eigene Dateien und austauschbar: `/usr/lib/gravinator/lib`, `/usr/lib/gravinator/fallback` (only used if missing in the system / nur, wenn sie im System fehlen).

| Component / Bestandteil | Version | Files / Dateien | License / Lizenz | Text |
|---|---|---|---|---|
| Qt (qtbase, qtsvg, qtimageformats, qtwayland) | 6.8.3 | `libQt6*.so.6`, `plugins` | LGPL-3.0-only or GPL-2.0/3.0; bundled parts: see text | `LICENSES-THIRD-PARTY.txt` |
| ICU | 73 | `libicu*.so.73` | Unicode-3.0/ICU | `icu.txt` |
| brotli | 1.0.9-2ubuntu0.1 | `libbrotlicommon.so.1`, `libbrotlidec.so.1` | MIT | `brotli.txt` |
| dbus | 1.12.20-2ubuntu4.3 | `libdbus-1.so.3` | AFL-2.1 or GPL-2.0-or-later | `dbus.txt` |
| e2fsprogs | 1.46.5-2ubuntu1.2 | `libcom_err.so.2` | MIT (libcom_err) | `e2fsprogs.txt` |
| expat | 2.4.7-1ubuntu0.14 | `libexpat.so.1` | MIT | `expat.txt` |
| fontconfig | 2.13.1-4.2ubuntu5 | `libfontconfig.so.1` | MIT/HPND | `fontconfig.txt` |
| freetype | 2.11.1+dfsg-1ubuntu0.4 | `libfreetype.so.6` | FTL or GPL-2.0-or-later | `freetype.txt` |
| gcc-12 | 12.3.0-1ubuntu1~22.04.5 | `libgcc_s.so.1`, `libstdc++.so.6` | GPL-3.0-or-later WITH GCC-exception-3.1 | `gcc-12.txt` |
| glib2.0 | 2.72.4-0ubuntu2.11 | `libglib-2.0.so.0`, `libgthread-2.0.so.0` | LGPL-2.1-or-later | `glib2.0.txt` |
| keyutils | 1.6.1-2ubuntu3 | `libkeyutils.so.1` | LGPL-2.0-or-later | `keyutils.txt` |
| krb5 | 1.19.2-2ubuntu0.13 | `libgssapi_krb5.so.2`, `libk5crypto.so.3`, `libkrb5.so.3`, `libkrb5support.so.0` | MIT and others | `krb5.txt` |
| libbsd | 0.11.5-1 | `libbsd.so.0` | BSD-3-Clause and others | `libbsd.txt` |
| libcap2 | 1:2.44-1ubuntu0.22.04.3 | `libcap.so.2` | BSD-3-Clause or GPL-2.0 | `libcap2.txt` |
| libffi | 3.4.2-4 | `libffi.so.8` | MIT | `libffi.txt` |
| libgcrypt20 | 1.9.4-3ubuntu3.3 | `libgcrypt.so.20` | LGPL-2.1-or-later | `libgcrypt20.txt` |
| libglvnd | 1.4.0-1 | `libEGL.so.1`, `libGL.so.1`, `libGLX.so.0`, `libGLdispatch.so.0` | MIT and others | `libglvnd.txt` |
| libgpg-error | 1.43-3 | `libgpg-error.so.0` | LGPL-2.1-or-later | `libgpg-error.txt` |
| libmd | 1.0.4-1build1 | `libmd.so.0` | BSD-3-Clause and others | `libmd.txt` |
| libpng1.6 | 1.6.37-3ubuntu0.7 | `libpng16.so.16` | libpng-2.0 | `libpng1.6.txt` |
| libx11 | 2:1.7.5-1ubuntu0.4 | `libX11-xcb.so.1`, `libX11.so.6` | MIT | `libx11.txt` |
| libxau | 1:1.0.9-1build5 | `libXau.so.6` | MIT | `libxau.txt` |
| libxcb | 1.14-3ubuntu3 | `libxcb-glx.so.0`, `libxcb-randr.so.0`, `libxcb-render.so.0`, `libxcb-shape.so.0`, `libxcb-shm.so.0`, `libxcb-sync.so.1`, `libxcb-xfixes.so.0`, `libxcb-xkb.so.1`, `libxcb.so.1` | MIT | `libxcb.txt` |
| libxdmcp | 1:1.1.3-0ubuntu5 | `libXdmcp.so.6` | MIT | `libxdmcp.txt` |
| libxkbcommon | 1.4.0-1 | `libxkbcommon-x11.so.0`, `libxkbcommon.so.0` | MIT and others | `libxkbcommon.txt` |
| libzstd | 1.4.8+dfsg-3build1 | `libzstd.so.1` | BSD-3-Clause or GPL-2.0 | `libzstd.txt` |
| lz4 | 1.9.3-2build2 | `liblz4.so.1` | BSD-2-Clause | `lz4.txt` |
| openssl | 3.0.2-0ubuntu1.31 | `libcrypto.so.3`, `libssl.so.3` | Apache-2.0 | `openssl.txt` |
| pcre3 | 2:8.39-13ubuntu0.22.04.1 | `libpcre.so.3` | BSD-3-Clause | `pcre3.txt` |
| systemd | 249.11-0ubuntu3.23 | `libsystemd.so.0` | LGPL-2.1-or-later | `systemd.txt` |
| util-linux | 2.37.2-4ubuntu3.6 | `libuuid.so.1` | BSD-3-Clause (libuuid) | `util-linux.txt` |
| wayland | 1.20.0-1ubuntu0.1 | `libwayland-client.so.0`, `libwayland-cursor.so.0`, `libwayland-egl.so.1` | MIT | `wayland.txt` |
| xcb-util | 0.4.0-1build2 | `libxcb-util.so.1` | MIT | `xcb-util.txt` |
| xcb-util-cursor | 0.1.1-4ubuntu1 | `libxcb-cursor.so.0` | MIT | `xcb-util-cursor.txt` |
| xcb-util-image | 0.4.0-2 | `libxcb-image.so.0` | MIT | `xcb-util-image.txt` |
| xcb-util-keysyms | 0.4.0-1build3 | `libxcb-keysyms.so.1` | MIT | `xcb-util-keysyms.txt` |
| xcb-util-renderutil | 0.3.9-1build3 | `libxcb-render-util.so.0` | MIT | `xcb-util-renderutil.txt` |
| xcb-util-wm | 0.4.1-1.1build2 | `libxcb-icccm.so.4` | MIT | `xcb-util-wm.txt` |
| xz-utils | 5.2.5-2ubuntu1.2 | `liblzma.so.5` | Public domain (liblzma) | `xz-utils.txt` |
| zlib | 1:1.2.11.dfsg-2ubuntu9.2 | `libz.so.1` | Zlib | `zlib.txt` |

## AppImage only / nur AppImage: start program / Startprogramm

Statically linked / fest eingebunden.

| Component / Bestandteil | Version | Files / Dateien | License / Lizenz | Text |
|---|---|---|---|---|
| AppImage type2-runtime | fedfad51ac |  | MIT | `appimage-type2-runtime.txt` |
| libfuse | 3.15.0, patched with / mit `mount.c.diff` (type2-runtime) |  | LGPL-2.1-only | `libfuse.txt` |
| squashfuse | 0.5.2 |  | BSD-2-Clause | `squashfuse.txt` |
| glibc | 2.39-0ubuntu8.14 |  | LGPL-2.1-or-later | `glibc.txt` |
| libzstd | 1.5.5+dfsg2-2ubuntu0.1 |  | BSD-3-Clause or GPL-2.0 | `libzstd.txt` |
| mimalloc | 2.1.2+ds-2 |  | MIT | `mimalloc.txt` |
| xz-utils | 5.6.1+really5.4.5-1ubuntu0.4 |  | Public domain (liblzma) | `xz-utils.txt` |
| zlib | 1:1.3.dfsg-3.1ubuntu2.3 |  | Zlib | `zlib.txt` |

## Laser firmware / Laser-Firmware (all packages / alle Pakete)

| Component / Bestandteil | Version | Files / Dateien | License / Lizenz | Text |
|---|---|---|---|---|
| GRBL, © Sungeun K. Jeon, Simen Svale Skogsrud | 1.1h (20190830) | built into the program / im Programm enthalten | GPL-3.0-or-later | `LICENSE` |
| avr-libc | 1:2.0.0+Atmel3.7.0-1 | linked into GRBL / in GRBL enthalten | BSD-3-Clause | `LICENSES-THIRD-PARTY.txt` |

GRBL source and the changes for lasers / GRBL-Quelltext und die Änderungen für Laser: `firmware/source`.

## Names / Namen

GRBL, Qt, Windows, PayPal and all other names belong to their owners. Gravinator is an independent project.
GRBL, Qt, Windows, PayPal und alle anderen Namen gehören ihren Inhabern. Gravinator ist ein unabhängiges Projekt.
