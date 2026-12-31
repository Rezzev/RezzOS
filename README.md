# RezzOS

**English** | [Русский](README.ru.md)

<img width="620" height="380" alt="RezzOS desktop preview" src="docs/screenshots/main.png" />

RezzOS is a minimalist, source-buildable Linux distribution based on the Linux kernel, BusyBox, musl libc, runit, and a compact X11 desktop. It is designed to stay small, transparent, and easy to understand, while still providing a practical desktop and a set of RezzOS-specific system utilities.

## Overview

RezzOS follows a simple philosophy: start with a small and predictable base, add only what is needed, and keep every layer easy to inspect and rebuild. The project is suitable for:

- lightweight desktop and test virtual machines;
- learning how a Linux distribution is assembled;
- building a custom minimal system from source;
- experimenting with a BusyBox + musl + runit userland.

The project is under active development. Some features may change or contain bugs; see [Important Notes](docs/NUANCES.md) for current caveats.

## Features

- **Small base system** — BusyBox 1.36.1 userland, musl 1.2.5, Bash 5.2, and runit service supervision.
- **Custom Linux kernel** — Linux 6.6.40 with a RezzOS configuration (`kernel.config`).
- **Lightweight X11 desktop** — JWM window manager and Xorg with native wallpaper support. The optional `rcomp` compositing manager is provided as source.
- **RezzOS terminal** — `rterm`, a minimal X11 terminal written for the project.
- **Standalone installer** — `rezzinstall` installs RezzOS to a disk/SSD without requiring GTK.
- **GTK3 control center** — graphical system configuration with `rezzconfig`.
- **Alpine package compatibility** — APK package management configured against the Alpine 3.20 repositories.
- **Service management** — runit services managed with `rsv` and a small `systemctl` compatibility wrapper.
- **Hardware and network helpers** — Wi-Fi with `iwd`/`dhcpcd` and `rezzwifi`, USB disks (`rezzusb`), audio (`rezzaudio`), timezone (`rezztz`), diagnostics (`rezzdoctor`, `rezzhw`), and user management (`rezzuser`).
- **Live and disk-installed workflows** — bootable ISO with a live environment and an on-disk installer, plus persistent state on a data disk.
- **Reproducible build automation** — single `build.sh` pipeline, `Makefile` helpers, and a GitHub Actions workflow that produces `rezzos.iso`.

## Screenshots

| Desktop | Terminal |
| --- | --- |
| ![RezzOS desktop](docs/screenshots/desktop.png) | ![RezzOS terminal](docs/screenshots/terminal.png) |

| Control Center | Installer |
| --- | --- |
| ![RezzOS control center](docs/screenshots/settings.png) | ![RezzOS installer](docs/screenshots/installer.png) |

## Core components

| Component | Version / role |
| --- | --- |
| Linux kernel | 6.6.40 |
| BusyBox | 1.36.1 |
| musl libc | 1.2.5 |
| Bash | 5.2 |
| runit | 2.1.2 |
| Alpine repositories | v3.20 `main` and `community` |
| Desktop | Xorg + JWM (optional `rcomp`) |

> Component versions are defined in [`build.sh`](build.sh). Update them there if you want to build with a different base.

## System requirements

For booting and testing the live image:

- 64-bit x86 processor (x86_64);
- at least 1 GB of RAM;
- a USB drive of at least 512 MB for writing the ISO;
- a disk or virtual disk for installation and persistent storage.

For building from source, Alpine Linux 3.20 is strongly recommended because RezzOS binaries are linked against musl.

## Quick start

### Boot the live image

1. Write `rezzos.iso` to a USB drive (Rufus, balenaEtcher, Ventoy, or `dd`) or attach it to a virtual machine.
2. Boot from the image and select a GRUB menu entry.
3. The GUI session starts automatically through the `gui` runit service. If you are on a console, run `startx`.

Default accounts in the live image:

| User | Password | Notes |
| --- | --- | --- |
| `root` | `rezzos` | System administrator |
| `user` | `rezzos` | Default desktop user; member of `wheel`, `audio`, `video`, `input`, and `netdev` |

Change the default passwords after installing the system:

```bash
passwd
rezzuser passwd user
```

Useful first steps:

```bash
help        # list RezzOS commands
config      # open the graphical control center (rezzconfig)
rezzconfig  # same control center
sudo rezzinstall # install RezzOS to a disk/SSD (no GTK required)
rezzwifi    # manage Wi-Fi (or use the desktop menu)
rezzdoctor  # check system health and persistent storage
```

### Try in QEMU

After building the image, `build.sh` also creates `disk.qcow2` if it does not exist. From the repository root:

```bash
make run
```

`make run` launches QEMU with the ISO and a 5 GB disk image. If KVM is unavailable, run QEMU without `-enable-kvm -cpu host`:

```bash
qemu-system-x86_64 -m 4G -smp 4 \
  -cdrom rezzos.iso -hda disk.qcow2 -boot d \
  -vga std -usb -device usb-tablet
```

## Desktop

The desktop is intentionally minimal:

- JWM is the window manager and reads its configuration from [`etc/system.jwmrc`](etc/system.jwmrc).
- Window title bars are hidden for all applications.
- Wallpaper is rendered by JWM natively.
- The session starts through [`etc/X11/xinit/xinitrc`](etc/X11/xinit/xinitrc): D-Bus, keyboard layout, then JWM.
- Right-clicking the desktop opens an application menu with **Control Center**, **Install RezzOS**, **Terminal**, **Text Editor**, **Image Viewer**, and **Process Monitor**.
- Vim is the default editor (`EDITOR`/`VISUAL` in `/etc/profile`) with a RezzOS configuration in [`etc/vim/vimrc`](etc/vim/vimrc). Nano, Vi/neatvi, and tmux are also available.
- Open-source GPU support: KMS drivers for NVIDIA Nouveau, AMDGPU/legacy Radeon, Intel i915, AST, QXL, and VMware, with matching firmware, Mesa OpenGL, Xorg modesetting/DDX drivers, Vulkan, and VA-API.

### Key bindings

| Shortcut | Action |
| --- | --- |
| Right-click desktop | Open application menu (Control Center, Install RezzOS, Terminal, Text Editor, Image Viewer, Process Monitor) |
| `Super + D` | Open application launcher (`dmenu_run`) |
| `Ctrl + Alt + T` | Open `rterm` terminal |
| `Super + Q` / `Alt + F4` | Close the focused window |
| `Alt + Tab` | Switch to the next stacked window |
| `Alt + F2` | Window action |
| `Alt + F10` | Maximize the focused window |
| `Alt + Left` / `Alt + Right` | Switch virtual desktops |
| `Print Screen` | Save a full-screen screenshot |
| `Alt + Print Screen` | Save a selected-area screenshot |

Additional JWM bindings and mouse actions are defined in [`etc/system.jwmrc`](etc/system.jwmrc).

### Optional compositing (`rcomp`)

`rcomp` is **not built or started by default**. Its source is included in [`src/rcomp.c`](src/rcomp.c) for users who want window shadows, fade effects, opacity handling, and damage-driven repainting.

To enable it, install the development packages and compile it manually:

```bash
apk add build-base libx11-dev libxcomposite-dev libxdamage-dev libxfixes-dev libxrender-dev
gcc -O2 -Wall -Wextra src/rcomp.c \
  -lX11 -lXcomposite -lXdamage -lXfixes -lXrender -lm \
  -o /usr/bin/rcomp
```

Then add this block to `/etc/X11/xinit/xinitrc` (or `~/.xinitrc`) right before the `exec jwm` line:

```sh
if command -v rcomp >/dev/null 2>&1; then
    rcomp &
fi
```

`rcomp` preserves the JWM root wallpaper while compositing windows. Run `rcomp --dump-config` to see its default configuration.

## Included tools

RezzOS ships a set of custom utilities in `usr/bin` and `usr/sbin`:

### System setup and administration

| Command | Description |
| --- | --- |
| `rezzconfig` / `config` | Graphical GTK3 control center for system configuration |
| `rezzinstall` / `install-rezzos` | Disk/SSD installer for RezzOS (does not require GTK) |
| `rezzkeymap` / `keymap` | Keyboard layout manager (US/RU, toggle shortcut, persistence) |
| `rezzuser` | Add/remove users, change passwords, lock accounts, manage groups |
| `font` / `rezzfont` | List, set, or show the console font |
| `swap` | Create and manage a swap file |
| `rezzrecovery` | Recovery mode helpers: status, recovery shell, services, mounts, logs, reboot |
| `rsv` | Runit service manager: list, status, start, stop, enable, disable, create |
| `systemctl` | Compatibility wrapper for basic service actions via runit |

### Diagnostics and information

| Command | Description |
| --- | --- |
| `rezzdoctor` | Health check for persistence, services, network, storage, and configuration |
| `rezzhw` | Hardware diagnostics: CPU, memory, PCI, USB, disks, network, graphics, firmware, battery, thermal |
| `rfetch` | System information banner with specs |
| `rtop` | Lightweight process monitor |
| `help` | Built-in command overview |

### Hardware, network, and peripherals

| Command | Description |
| --- | --- |
| `rezzwifi` | Wi-Fi manager built on `iwd`/`iwctl` and `dhcpcd` |
| `rezzusb` | USB/removable disk manager: list, mount, unmount, eject, format, fsck |
| `rezzaudio` | ALSA audio control: status, volume, mute, test tone |
| `rezztz` | Timezone viewer and setter with persistent configuration |

### Desktop and power

| Command | Description |
| --- | --- |
| `rterm` | Minimal X11 terminal (also accessible as `xterm`) |
| `poweroff` / `halt` / `reboot` | Clean power management commands |
| `shutdown` | Multi-purpose shutdown utility |
| `suspend` / `hibernate` | Suspend and hibernate helpers |
| `scrot` | Screenshot utility (bound to `Print Screen`) |

More details about individual commands are available in [`docs/COMMANDS.md`](docs/COMMANDS.md).

## Package management

RezzOS uses Alpine's `apk` tooling and the Alpine 3.20 `main` and `community` repositories. Repository configuration is written to `/etc/apk/repositories` during the build.

```bash
apk update
apk search <query>
apk add <package>
apk info <package>
apk del <package>
```

Packages installed in a live session live in the RAM root filesystem and do not survive a reboot. On an installed system, `apk` works normally on the target root filesystem. To include a package in the live image, add it to `build.sh`; the build itself installs its dependency set from `dl_cache/`.

## Services

Services are supervised by runit from `/etc/runit/runsvdir/default` and are defined in `/etc/sv/<service>`. The `rsv` helper is the recommended interface:

```bash
rsv list
rsv available
rsv status <service>
rsv up <service>
rsv down <service>
rsv restart <service>
rsv enable <service>
rsv disable <service>
```

Available service scripts include `audio`, `dbus`, `dhcpcd`, `dropbear`, `gui`, `iwd`, `network`, `ntpd`, `syslogd`, `tty1`–`tty4`, `ttyS0`, and `usbmount`. `iwd` and `dhcpcd` are enabled by default; `dhcpcd` only manages Wi-Fi interfaces (`wl*`), while wired interfaces are configured by `init` with `udhcpc` or a saved static configuration.

On live systems, enabled services and configuration can be persisted to `/mnt/disk` when a suitable ext4 data disk is available. On installed systems, `/mnt/disk` and swap are mounted through `/etc/fstab`.

## Persistent storage

A live RezzOS session runs from an in-memory root filesystem. When a compatible ext4 data disk is present, RezzOS can keep state across reboots in `/mnt/disk`:

- user accounts, passwords, and home directories;
- saved Wi-Fi profiles;
- enabled services;
- hostname, keyboard layout, timezone, console font;
- swap file and network settings.

The installer writes a full system to the chosen target disk for a conventional installed setup.

## Building from source

### Prerequisites

Alpine Linux 3.20 is recommended (directly, in a container, or through Docker). RezzOS binaries must link against musl.

Install the build dependencies:

```bash
apk add bash build-base ca-certificates coreutils findutils \
  cpio e2fsprogs fakeroot pkgconf qemu-img \
  wget tar gzip bzip2 xz file gawk diffutils \
  flex bison perl bc linux-headers openssl-dev elfutils-dev \
  grub grub-bios grub-efi xorriso mtools \
  gtk+3.0-dev libx11-dev libxft-dev \
  gtksourceview-dev
```

> `gtk+3.0-dev` is required for GTK3-based tools such as the control center (`rezzconfig`), not for the `rezzinstall` installer.

`build.sh` checks for the core commands `wget`, `tar`, `make`, `gcc`, `cpio`, `gzip`, `qemu-img`, `mkfs.ext4`, and `fakeroot`. To produce a bootable ISO, `grub-mkrescue` and `xorriso` are also required; without them, the script finishes with a kernel rootfs but skips `rezzos.iso`.

### Clone and build

```bash
git clone https://github.com/Rezzev/RezzOS.git
cd RezzOS
sudo ./build.sh
# or
doas ./build.sh
```

During the build, `build.sh` asks:

```text
Download RezzOS kernel? (y/n):
```

- Answer `y` to download the prebuilt `bzImage`.
- Answer `n` to skip the download and use an existing `bzImage`, or to build the kernel from source if none is present.

For non-interactive builds, set `KERNEL_ANSWER=y` or `KERNEL_ANSWER=n`. Set `FORCE_REBUILD_KERNEL=1` to always rebuild the kernel from the current `kernel.config` (this takes precedence over the download prompt and cache).

The build runs these stages:

1. Download/build BusyBox 1.36.1.
2. Download or build the Linux 6.6.40 kernel and verify required kernel options.
3. Assemble the root filesystem and copy RezzOS configurations.
4. Download and unpack Alpine packages into the rootfs.
5. Install GUI dependencies with `apk.static`.
6. Compile RezzOS tools (`rezzconfig`, `rezzinstall`, `rterm`, `rtop`, `setconsolefont`).
7. Download external utilities and configure `apk`.
8. Pack `rootfs.cpio.gz`.
9. Build `rezzos.iso` with GRUB if `grub-mkrescue` and `xorriso` are available.

Build outputs in the repository root:

| Output | Description |
| --- | --- |
| `bzImage` | Kernel image |
| `rootfs.cpio.gz` | Initial ramdisk / root filesystem |
| `rezzos.iso` | Bootable ISO image with GRUB menu |
| `disk.qcow2` | 5 GB test disk for QEMU |
| `dl_cache/` | Cached downloads (sources, APKs, tools) |

To force a kernel rebuild non-interactively:

```bash
KERNEL_ANSWER=n FORCE_REBUILD_KERNEL=1 ./build.sh
```

### Makefile targets

```bash
make            # build host-side tools available on the current system
make static-tools
make installer-tools  # build rezzinstall without GTK
make gtk-tools        # requires GTK3 development headers (rezzconfig)
make x11-tools        # requires X11/Xft development headers
make build      # run ./build.sh
make run        # boot rezzos.iso in QEMU
make clean      # remove build outputs and caches
```

> `make run` uses KVM (`-enable-kvm -cpu host`). On systems without KVM, use the plain QEMU command shown in [Try in QEMU](#try-in-qemu).

### GitHub Actions

The workflow in [`.github/workflows/build-iso.yml`](.github/workflows/build-iso.yml) builds the full ISO in an `alpine:3.20` container on GitHub-hosted Ubuntu runners.

It runs on:

- pushes to `main`;
- tags matching `v*`;
- pull requests to `main`;
- manual `workflow_dispatch`.

Push and pull-request builds rebuild the kernel automatically when `kernel.config` changes; otherwise they reuse the `bzImage` archived by the latest successful `main` build. Tag builds reuse the archived kernel. A manual `workflow_dispatch` run also reuses the archive by default; enable `rebuild_kernel` to force a fresh kernel build from the current `kernel.config`. Successful builds upload:

- `rezzos.iso`
- `rezzos.iso.sha256`
- `bzImage`

as the `rezzos-iso` artifact (retained for 30 days).

## Installation

See the full guide in [`docs/HOW_INSTALL.md`](docs/HOW_INSTALL.md).

Short version:

1. Boot from the ISO in UEFI/BIOS or a virtual machine.
2. Right-click the desktop and choose **Install RezzOS**, or run `sudo rezzinstall` in a terminal.
3. Select the target disk or partition carefully.
4. Complete the installer prompts and confirm.
5. Reboot and remove the installation media.

> The installer writes directly to the selected disk. Double-check the target device before confirming; existing data on that disk will be lost.

## Project structure

```text
.
├── build.sh                 # Main build pipeline (BusyBox, kernel, rootfs, ISO)
├── init                     # Early boot script and live/installed setup
├── kernel.config            # Kernel configuration fragment used by build.sh
├── Makefile                 # Host tool, build, run, and clean targets
├── etc/                     # System configuration, runit services, JWM, X11, Vim
├── usr/                     # Custom commands, scripts, desktop files, assets
├── root/                    # Root user dotfiles and configuration
├── src/                     # C sources for RezzOS tools
├── iso/                     # GRUB configuration for the ISO
├── docs/                    # Documentation and documentation assets
│   └── screenshots/         # Screenshots referenced by README
├── dl_cache/                # Downloaded build inputs (generated, gitignored)
└── .github/workflows/       # CI/CD workflows
```

## Documentation

- [Commands](docs/COMMANDS.md) — RezzOS utilities and commands
- [Build guide](docs/BUILD_GUIDE.md) — build instructions
- [Installation](docs/HOW_INSTALL.md) — installing RezzOS
- [Important notes](docs/NUANCES.md) — development caveats and first-boot notes
- [Contributing](docs/CONTRIBUTING.md) — contributor guide
- [Russian README](README.ru.md) — Russian version of this document

## Contributing

Contributions are welcome. Before opening a pull request, please read [`docs/CONTRIBUTING.md`](docs/CONTRIBUTING.md). In short:

1. Fork the repository.
2. Create a topic branch.
3. Keep changes focused and documented.
4. Test build/configuration changes where possible.
5. Open a pull request with a clear description of what changed and why.

If you find a bug, report it through GitHub Issues with the steps to reproduce, expected behavior, and relevant logs or screenshots.

## Contributors

Thanks to everyone who contributes to RezzOS:

- [@Rezzev](https://github.com/Rezzev) — project creator, architecture, build system, Lua integration, support, and general development
- [@Kenyka kenykovich](https://github.com/keeniGithub) — GUI, JWM integration, desktop environment, SSH, multi-user support, service management, interface improvements
- [@neko_qt](https://github.com/neko-qt) — rezz utils, build improvements, kernel configuration, init fixes
- [@drawiks](https://github.com/drawiks) — Wi-Fi stack, rezzwifi, iwd, rezzusb, rezztz, installation fixes, kernel configuration, and other improvements
- [@tanukis0408](https://github.com/tanukis0408) — package updates, fixes, and other contributions
- [@wqreloxz](https://github.com/wqreloxz) — service scripts, package manager, init improvements
- [@TOPDATOP](https://github.com/topdatop01) — wireless support, iwd, dhcpcd
- [@thebiggestlarp](https://github.com/thebiggestlarp) — developer of rfetch
- [@superuserdo-sudo](https://github.com/superuserdo-sudo) — init security layer development

## Links and contacts

- Repository: [github.com/Rezzev/RezzOS](https://github.com/Rezzev/RezzOS)
- Website: [rezzev.github.io/RezzOS-web](https://rezzev.github.io/RezzOS-web/)
- Telegram: [@Loexez](https://t.me/Loexez)
- Telegram channel: [@Losk149](https://t.me/Losk149)

## License

RezzOS is distributed under the **GNU General Public License v3.0**. See [`LICENSE`](LICENSE) for the full text.
