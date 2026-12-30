# Contributing to RezzOS

Thank you for your interest in improving **RezzOS**, a lightweight, source-buildable Linux distribution. This guide explains how to prepare changes, test them, and submit a pull request.

## Before you start

- Read the [README](../README.md), [build guide](BUILD_GUIDE.md), and [important notes](NUANCES.md).
- Search existing GitHub Issues and pull requests before starting work to avoid duplicates.
- For larger changes, open an issue first so the approach can be discussed.

## Development workflow

1. Fork the repository on GitHub.
2. Clone your fork and create a topic branch:

   ```bash
   git clone https://github.com/<your-user>/RezzOS.git
   cd RezzOS
   git switch -c fix/short-description
   ```

3. Make focused changes. Keep unrelated formatting or cleanup out of the same pull request.
4. Test your changes as far as your environment allows.
5. Commit with a clear message in English or Russian.
6. Push the branch to your fork and open a pull request against `main`.

## Commit messages

Use short, descriptive messages that explain what changed and why. Examples:

```text
feat(network): persist saved Wi-Fi profiles to /mnt/disk
fix(rezzconfig): run package actions through sudo
docs: synchronize English and Russian README files
```

## Code and documentation style

### Shell scripts

- Use `#!/bin/sh` for POSIX scripts unless Bash features are required.
- Quote variables and prefer `case` over long chains of `if` statements.
- Validate user input before passing it to root commands.
- Make shell scripts executable in Git (`chmod +x`).
- Check syntax before committing:

  ```bash
  for f in init usr/bin/help usr/bin/rsv usr/bin/rezzwifi etc/sv/*/run; do
      sh -n "$f" || exit 1
  done
  ```

### C programs

- Compile with warnings enabled (`-Wall -Wextra`) and keep the code C99-compatible.
- `rezzconfig` uses GTK3; `rezzinstall` must stay free of GTK dependencies.
- Compile individual tools with the `Makefile` targets where possible:

  ```bash
  make installer-tools
  make gtk-tools
  make x11-tools
  ```

### System configuration

- Keep JWM configuration in `etc/system.jwmrc`; `root/.jwmrc` is a symlink to it.
- Keep runit service definitions in `etc/sv/<name>/run` and default enables in `etc/runit/runsvdir/default/`.
- Use Alpine's `apk` for package management. RezzOS does not ship a separate `pkg` command.
- Do not reintroduce GTK into `rezzinstall` or make `rcomp` mandatory.

### Documentation

- Update both [README.md](../README.md) and [README.ru.md](../README.ru.md) when user-facing behavior changes.
- Document only commands and files that exist in the repository.
- Check relative links and Markdown code fences before submitting.

## Testing

A full ISO build requires Alpine Linux 3.20 (or a container) and the dependencies listed in the [build guide](BUILD_GUIDE.md):

```bash
./build.sh
```

For non-interactive builds, set `KERNEL_ANSWER=y|n`. To force a kernel rebuild from `kernel.config`, set `FORCE_REBUILD_KERNEL=1`.

Useful checks that do not require a full ISO build:

```bash
# Shell syntax
sh -n init

# C syntax / compilation
make installer-tools gtk-tools x11-tools

# Repository consistency
git diff --check
grep -rnw 'pkg' --exclude-dir=.git . || true
```

If you changed `kernel.config` or the Wi-Fi/network stack, mention that in the pull request and, when possible, test in QEMU or on real hardware.

## Pull requests

A good pull request includes:

- a short summary of the problem and the chosen fix;
- the files or subsystems affected;
- testing performed, including why a test could not be run if applicable;
- screenshots for visible GUI or desktop changes.

By contributing, you agree that your changes are licensed under the project's **GNU General Public License v3.0**.
