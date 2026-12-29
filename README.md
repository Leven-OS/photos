# Photos

Picture viewer with basic editing. Part of [Leven OS](https://github.com/Leven-OS).

![Photos](docs/screenshot.png)

## What it does
- Overview and single picture, slideshow, full screen
- Rotate, flip, crop, brightness and contrast, with undo
- Picture details, set as wallpaper, move to trash

## Layout
| Folder | Contents |
|---|---|
| `qml/` | overview, viewer, edit and info sidebars, crop |
| `src/` | drawing canvas, decoding, previews |
| `core/` | Rust: folder listing, EXIF, edits, animation, previews, memory limits |

Translations are in `translations/` folders; texts in code are English.

## Depends on
[design](https://github.com/Leven-OS/design) (elements and colours), [platform](https://github.com/Leven-OS/platform) (`services`).

## Install
Ubuntu 26.04. Download `leven-photos` from [Releases](https://github.com/Leven-OS/photos/releases) and `leven-design` from [design](https://github.com/Leven-OS/design/releases), then:

```bash
sudo apt install ./leven-design_*.deb ./leven-photos_*.deb
```

Flatpak: yes: it works on pictures, with access to your files.

```bash
flatpak install ./leven-photos.flatpak
```

## Build and test
Ubuntu 26.04 with Qt 6 and KF6.

```bash
cmake -S . -B build -G Ninja && ninja -C build && ctest --test-dir build
```
The shared parts are downloaded from Leven-OS. To use local copies, add `-DPARTS=<folder with design and platform>`.
Click tests that need the whole system are in [leven](https://github.com/Leven-OS/leven).

## Before you change it
Look and behaviour: [9. Design language of the apps](https://github.com/Leven-OS/docs/blob/main/docs/specification/09-app-language.md). Shared elements belong to `design`, no private copies here.

Licence: GPL-3.0-or-later.
