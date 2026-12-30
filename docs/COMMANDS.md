# RezzOS Commands

This page lists the custom RezzOS utilities and the system tools available in the image.

## System setup and administration

| Command | Description |
|---------|-------------|
| `rezzinstall` / `installer` / `install-rezzos` | Interactive terminal installer. Installs RezzOS to a disk/SSD and does not require GTK. Run as root. |
| `rezzconfig` / `config` / `rezzcontrol` | GTK3 control center: wired and Wi-Fi network settings, hostname, font, keyboard, swap, services, users, packages, installer launcher, and power controls. |
| `rezzkeymap [current \| set <layout> [toggle] \| ru \| us]` | Keyboard layout manager. Applies layouts in X11 and persists them to `/etc/keymap.conf` and `/mnt/disk/etc/keymap.conf`. |
| `rezzuser <list \| add \| remove \| passwd \| lock \| unlock \| groups \| group-add \| group-del>` | User account and group management utility. |
| `font [list \| set <name> \| current]` | Console font switcher. Also available as `rezzfont` in the built image. |
| `swap [create [size] \| on \| off \| status \| remove]` | Create and manage a swap file on `/mnt/disk`. |
| `rezzrecovery <status \| enter \| leave \| shell \| services \| mounts \| logs \| reboot \| poweroff>` | Recovery mode helper in `/usr/sbin`. |
| `rsv <list \| available \| status \| log \| up \| down \| restart \| enable \| disable \| create>` | Runit service manager. Enables/disables services in `/etc/runit/runsvdir/default` and persists markers on `/mnt/disk/services`. |
| `systemctl <enable \| disable \| start \| stop \| restart \| status> <service>` | Small compatibility wrapper for basic service actions through runit. |

## Network and Wi-Fi

| Command | Description |
|---------|-------------|
| `rezzwifi status` | Show the Wi-Fi adapter, link state, and IP address. |
| `rezzwifi scan` | Start a scan and list available networks. |
| `rezzwifi list` | Show the results of the last scan. |
| `rezzwifi connect <SSID> [passphrase]` | Connect to a network. If no passphrase is given, it is read from the terminal with echo disabled. |
| `rezzwifi disconnect` | Disconnect the current Wi-Fi link. |
| `rezzwifi known` | List saved Wi-Fi networks. |
| `rezzwifi forget <SSID>` | Forget a saved network and remove its profile from the data disk. |
| `rezzwifi menu` | Interactive text menu. |
| `rezzusb list \| status` | List removable disks/partitions and volumes mounted by `rezzusb`. |
| `rezzusb mount \| umount \| eject <device>` | Mount, unmount, or eject a USB partition/disk. |
| `rezzusb format <device> [vfat \| exfat \| ext4]` | Format a partition or disk. |
| `rezzusb fsck <device>` | Check and repair a filesystem. |

The `iwd` and `dhcpcd` services are enabled by default. `dhcpcd` only manages Wi-Fi interfaces (`wl*`); wired interfaces are configured by `init` with `udhcpc` or a persisted static configuration. `rezzwifi` can be run by the desktop user and uses passwordless `sudo` to manage the stack.

## Diagnostics and information

| Command | Description |
|---------|-------------|
| `rezzdoctor` | Health check for persistent storage, services, network, memory, swap, accounts, and tools. |
| `rezzhw [cpu \| memory \| pci \| usb \| disks \| network \| graphics \| firmware \| battery \| thermal \| mounts \| all]` | Hardware diagnostics utility. |
| `rfetch` | System information banner with logo and basic specs. |
| `rtop` | Lightweight process monitor. |
| `help` | Built-in command overview. |

## Audio and time

| Command | Description |
|---------|-------------|
| `rezzaudio <status \| list \| set <0-100> \| mute \| unmute \| toggle \| test>` | ALSA audio control utility. |
| `rezztz` | Show the current timezone and clock. |
| `rezztz list <Region>` | List timezones in a region. |
| `rezztz set <Region/City>` | Set and persist the timezone. |

## Package management (Alpine apk)

RezzOS uses Alpine's `apk` directly; there is no separate `pkg` command. Repository configuration is in `/etc/apk/repositories`.

| Command | Description |
|---------|-------------|
| `apk update` | Refresh package indexes from Alpine repositories. |
| `apk search <query>` | Search for available packages. |
| `apk add <package>` | Install a package and its dependencies. |
| `apk info` | List installed packages. |
| `apk info <package>` | Show package information. |
| `apk del <package>` | Remove an installed package. |

Packages installed in a live session live in the RAM root filesystem and are not restored after reboot. On an installed system, packages are installed normally on the target root filesystem.

## Desktop and power management

| Command | Description |
|---------|-------------|
| `rterm` | Minimal X11 terminal (also available as `xterm`). |
| `poweroff` / `halt` | Shut down the system cleanly. |
| `reboot` | Reboot the system cleanly. |
| `suspend` | Suspend the system. |
| `hibernate` | Hibernate the system (requires swap). |
| `shutdown [-h \| -r \| -s \| -z] [time]` | Multi-purpose shutdown utility. |
| `scrot` | Screenshot utility, bound to `Print Screen` and `Alt+Print Screen`. |

The JWM desktop opens a right-click application menu with Control Center, Install RezzOS, Terminal, Text Editor, Image Viewer, and Process Monitor. `Super + D` opens `dmenu_run` and `Ctrl + Alt + T` opens `rterm`.

## Font and display

| Command | Description |
|---------|-------------|
| `font list` | List available built-in kernel console fonts. |
| `font set <name>` | Change the console font (for example, `font set SUN12x22` or `font set TER16x32`). |
| `font current` | Show the currently active console font. |
