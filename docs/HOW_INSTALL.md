# Installing RezzOS

*This guide is intended for first-time and non-expert users.*

Installing RezzOS is straightforward, but the installer writes directly to a disk or partition. Review the target device carefully before confirming.

---

## Step 1: Requirements

Before starting the installation, make sure your system meets these requirements:

- A USB flash drive with at least 512 MB of storage capacity
- A computer with a 64-bit x86 processor
- At least 1 GB of RAM
- A disk, SSD, or virtual disk for the RezzOS installation
- A working internet connection if you plan to download the installation image

---

## Step 2: Obtain the RezzOS installation image

You can install RezzOS in one of these ways:

- Download a prebuilt ISO image from the official GitHub Releases page
- Or build the ISO image yourself by following the [Build Guide](BUILD_GUIDE.md)

---

## Step 3: Write the ISO image to the USB flash drive

Write the ISO image to a USB flash drive using a tool such as:

- Rufus (Windows)
- Ventoy
- balenaEtcher
- `dd`

Make sure the USB drive is prepared correctly before booting from it.

---

## Step 4: Boot the system from the USB drive

1. Insert the USB flash drive into the computer.
2. Restart the computer.
3. Enter the BIOS/UEFI setup or the boot menu.
4. Select the USB drive as the boot device.
5. From the GRUB menu, choose the first entry to start RezzOS.

After the system loads, the RezzOS desktop starts automatically. If you are at a text console instead, log in as `root` or `user` and run `startx` to start the graphical session.

---

## Step 5: Install RezzOS to the hard disk

The installer is an interactive terminal program and does not require GTK.

1. Open the desktop application menu by right-clicking an empty area of the desktop and select **Install RezzOS**.
2. Alternatively, open a terminal (`Ctrl+Alt+T`) and run:

   ```bash
   sudo rezzinstall
   ```

3. Follow the on-screen prompts to choose the target disk or partition and enter the requested system settings.
4. Review the summary carefully and confirm the installation.
5. Wait for the installer to finish copying the system and setting up the bootloader.

The installer may ask you to choose the target disk or partition. Carefully review the selected destination to avoid data loss.

> **Warning:** the selected disk or partition will be erased. Back up any important data before continuing.

---

## Step 6: Finalize the installation

When the installation process is complete, restart the computer. If prompted, remove the USB flash drive before booting from the internal storage.

Once the system starts successfully, you can use RezzOS normally.

---

## Important notes

- This guide describes the general-purpose installation flow.
- Review all installation prompts carefully before confirming.
- If additional clarification is needed, refer to the other documentation files in the repository.
- Since the project is still in development, you may encounter bugs and issues during installation or within the installer itself.

We recommend proceeding with caution when choosing the target drive and installation options.

Thank you for choosing RezzOS.
