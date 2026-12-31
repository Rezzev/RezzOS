# Important Notice

RezzOS is currently under active development and is not yet a fully finished product. As such, users should be prepared for possible bugs, instability, or incomplete functionality.

If you encounter any issues, we encourage you to report them via GitHub Issues or through the project's Telegram channel so that they can be reviewed and addressed.

---

## Network configuration

Network support is available on first boot:

- Wired interfaces are configured automatically by `init` using `udhcpc`, or by a saved static configuration from `rezzconfig`.
- Wi-Fi support (`iwd` and `dhcpcd`) is enabled by default. Use `rezzwifi` (`rezzwifi menu`, `rezzwifi scan`, `rezzwifi connect <SSID>`) or the **Network** tab in `rezzconfig` to scan and connect.
- The `dhcpcd` service only manages Wi-Fi interfaces (`wl*`), so it does not conflict with `udhcpc` on wired interfaces. Its resolver hook is disabled in favour of a RezzOS hook that updates `/etc/resolv.conf` only when a Wi-Fi lease supplies DNS and keeps the wired resolver as a fallback.
- Saved Wi-Fi profiles are copied to `/mnt/disk/var/lib/iwd` when a persistent data disk is mounted, and restored at the next live boot.

A newly installed system with a wired connection should have network access after the first boot without extra configuration. Wi-Fi networks still need to be selected and authenticated once; after that, `iwd` can reconnect automatically.

---

## Live sessions and package installation

The live system root filesystem runs from RAM. Packages installed with `apk` in a live session are not restored after reboot; add packages to `build.sh` if they should be included in the image, or use an installed system for normal package management.

---

## Recommended user awareness

Because RezzOS is still in development, it is strongly recommended that users:

- Exercise caution when using the system in production or critical workflows
- Report issues promptly when they are discovered
- Stay informed about updates and changes in the project documentation

We appreciate your understanding and support as RezzOS continues to evolve.
