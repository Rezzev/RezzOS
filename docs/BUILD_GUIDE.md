# RezzOS Build Guide

Follow this guide to build RezzOS from source.

## Prerequisites

Alpine Linux 3.20 is strongly recommended, either installed directly or inside a container, because RezzOS binaries link against musl.

First, clone the repository:

```bash
git clone https://github.com/Rezzev/RezzOS.git
cd RezzOS
```

Then install the required build dependencies:

```bash
apk add bash build-base ca-certificates coreutils findutils \
  cpio e2fsprogs fakeroot pkgconf qemu-img \
  wget tar gzip bzip2 xz file gawk diffutils \
  flex bison perl bc linux-headers openssl-dev elfutils-dev \
  grub grub-bios grub-efi xorriso mtools \
  gtk+3.0-dev libx11-dev libxft-dev \
  gtksourceview-dev
```

`gtk+3.0-dev` is needed for `rezzconfig`; the `rezzinstall` installer does not require GTK.

## Build

Run the build as root or with `sudo`/`doas`:

```bash
sudo ./build.sh
# or
doas ./build.sh
```

The build starts with the prompt:

```text
Download RezzOS kernel? (y/n):
```

- `y` downloads the prebuilt kernel image and uses it.
- `n` reuses an existing `bzImage` or builds Linux 6.6.40 from source.

For non-interactive builds, set `KERNEL_ANSWER=y` or `KERNEL_ANSWER=n`. To force a rebuild from the current `kernel.config`, run:

```bash
KERNEL_ANSWER=n FORCE_REBUILD_KERNEL=1 ./build.sh
```

The pipeline performs these stages:

1. Download and build BusyBox.
2. Download or build the Linux kernel and verify required kernel options.
3. Assemble the live root filesystem and copy RezzOS configuration.
4. Download and unpack Alpine packages into the rootfs.
5. Install GUI dependencies with `apk.static`.
6. Compile RezzOS tools (`rezzconfig`, `rezzinstall`, `rterm`, `rtop`, `setconsolefont`).
7. Download external utilities and configure Alpine `apk`.
8. Pack `rootfs.cpio.gz`.
9. Build `rezzos.iso` with GRUB when `grub-mkrescue` and `xorriso` are available.

The build outputs are `bzImage`, `rootfs.cpio.gz`, `rezzos.iso` (when the ISO toolchain is present), and `disk.qcow2` for QEMU testing.

The GitHub Actions workflow in `.github/workflows/build-iso.yml` builds the full ISO in an `alpine:3.20` container. Push and pull-request builds automatically rebuild the kernel when `kernel.config` changes; otherwise they reuse the `bzImage` archived by the latest successful `main` build. Tag builds reuse the archived kernel. A manual `workflow_dispatch` run can force a rebuild from the current `kernel.config` by enabling `rebuild_kernel`.
