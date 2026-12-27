# Gravinator

**English** | [Deutsch](README.de.md)

Free software for engraving and cutting with GRBL lasers on Linux and Windows. Native application in C++ with Qt 6, user interface in English and German.

![Gravinator](docs/en-1-design.png)

## Features

- Import, arrange and engrave or cut images, text, SVG, DXF and G-code
- Laser power, speed and passes for each object, preview of the laser path
- Weak focus light with one click, manual Z axis
- Trace the frame, material test, calibrate dimensions, return to the origin
- GRBL update for controllers with ATmega328P, with a backup of the old firmware
- Program updates directly from here, only after you click

## New: milling with Carvinator

**Since version 1.1:** Gravinator can now mill as well. One click on **Laser | Router** at the top right opens Carvinator for the CNC 3018 and similar GRBL machines.

- Cutting out with holding tabs, V-carved lettering, pockets, holes and circuit boards (Gerber and drill files)
- 3D reliefs from images; an AI turns photos into a height map, entirely without internet
- Preview of the finished workpiece with bits and duration
- Guided height setting with a sheet of paper

| Designing a sign | What the finished workpiece looks like |
|---|---|
| ![Carvinator: designing a sign](docs/en-6-carvinator.png) | ![Preview of the milled sign](docs/en-7-milling-preview.png) |

![3D relief from a photo](docs/en-8-relief.png)

## Screenshots

| Preview: brown is engraved, blue is travel | Engraving with progress |
|---|---|
| ![Preview: brown is engraved, blue is travel](docs/en-2-preview.png) | ![Engraving with progress](docs/en-3-engraving.png) |

| GRBL update | Material test |
|---|---|
| ![GRBL update](docs/en-4-grbl-update.png) | ![Material test](docs/en-5-material-test.png) |

## Install

All files: [latest release](https://github.com/NatorWorks/Gravinator/releases/latest)

| System | File and command |
|---|---|
| Windows 10 / 11 (64-bit) | double-click `Gravinator-VERSION-Setup.exe` |
| Debian 12+, Ubuntu 22.04+, Linux Mint 21+ | `sudo dpkg -i gravinator_VERSION_amd64.deb` |
| Fedora | `sudo rpm -Uvh gravinator-VERSION-1.x86_64.rpm` |
| Others (AppImage) | `chmod +x Gravinator-VERSION-x86_64.AppImage`, then start it |

All packages are complete: Qt, image formats and the GRBL firmware are included, nothing is downloaded later.

AppImage only: to reach the laser without administrator rights, choose **Laser → Set up USB access** once and plug the USB cable in again. The packages do this themselves.

**Windows warning:** the installer is not signed with a purchased certificate, so Windows shows "Windows protected your PC". Click "More info" and "Run anyway".

## First steps

1. Put on safety glasses for the wavelength of your laser.
2. Plug in the USB cable, **Connect**. The baud rate is found automatically.
3. **Switch focus light on**: the laser glows very weakly (1 % by default) until the spot is sharp. It switches itself off after 120 seconds.
4. Move the head to the lower left corner of the material, **Set origin here**.
5. Import a file, set **Laser power** and **Speed**.
6. **Trace frame**, then **Start engraving**.

Values for a new material: use the material test in the **Laser** menu.

## Carvinator: milling with the CNC 3018

Switch between **Laser** and **Router** at the top right. **Unplug the laser first**, because laser and spindle share one output of the controller.

1. **Workpiece:** enter material, size and thickness.
2. **What should be milled?** Click an object: cut out, opening, line, lettering, pocket, drill, 3D relief or circuit board tracks (Gerber and drill files).
3. **Zero point:** move the bit above the front left corner and set it.
4. **Start milling:** the program names the bit and helps you set the height with a sheet of paper.

## Updates

Gravinator asks this page for a new version when it starts (can be switched off) or from the **Help** menu. Nothing is installed until you click, and every file is compared with the checksum from GitHub first.

## Uninstall

- **In the program:** Help menu
- **Windows:** Settings → Apps → Gravinator
- **Linux:** in the software manager, or `sudo apt purge gravinator` (Debian, Ubuntu, Mint) or `sudo dnf remove gravinator` (Fedora)

Projects and images are always kept.

## Troubleshooting

- **Laser not listed on Windows:** the USB driver (usually CH340) is missing. Windows Update offers it under "Optional updates".
- **Laser not listed on Linux (CH340):** on some systems `brltty` (a service for braille displays) occupies the port. If you do not use a braille display: `sudo apt remove brltty`, then plug in USB again.
- **Engraving always starts at the origin or at the head:** choose "Position: as drawn" in the Job box.
- **Dark dots:** laser mode `$32` must be 1. Gravinator offers this at the start.
- **Window does not open on Linux:** `QT_QPA_PLATFORM=xcb gravinator`. Wayland and X11 are both supported.

## Update GRBL

Works directly over USB for controllers with ATmega328P and boot loader (Arduino Uno/Nano and compatible laser boards). The chip is checked and the old firmware is saved before writing. ESP32 and STM32 controllers can be used, but not updated.

## Build

    sudo apt install g++ cmake qt6-base-dev libqt6svg6-dev libgl1-mesa-dev
    cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j

Windows version: [packaging/windows/BUILD.md](packaging/windows/BUILD.md).

## Donate

The coffee cup button in the program opens the PayPal donation page of Sascha Pape in the browser.

## Safety

Laser light can permanently damage your eyes and start fires. Always wear safety glasses for the wavelength of your laser, provide extraction and never leave the laser running unattended. The program comes without warranty (see license).

## License

© 2026 Sascha Pape, GPL-3.0-or-later, see [LICENSE](LICENSE). Included third-party components, their licenses and source code: [THIRD-PARTY.md](THIRD-PARTY.md). Parts of the program code, the texts and the packaging scripts were created with AI assistance (Claude).

Gravinator is an independent project and is not affiliated with the developers of GRBL or Qt or with laser manufacturers.
