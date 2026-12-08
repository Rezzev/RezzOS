/*
 * rezzinstall.c — single-file GTK3 installer wizard for RezzOS.
 *
 * Build:
 *   gcc -O2 -Wall -Wextra -o rezzinstall rezzinstall.c \
 *       $(pkg-config --cflags --libs gtk+-3.0)
 */

#define _GNU_SOURCE

#include <gtk/gtk.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/* ====================================================================== */
/* Embedded backend script (generated from backend.sh)                    */
/* ====================================================================== */

static const char backend_script[] =
"#!/bin/sh\n"
"# RezzOS installer backend. Started by rezzinstall as \"/bin/sh <this file>\".\n"
"# Settings arrive in environment variables. BOTH PASSWORDS are read from stdin\n"
"# (one per line) so they never show up in the environment, in `ps` or in logs.\n"
"set -e\n"
"umask 022\n"
"PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin\n"
"export PATH\n"
"LC_ALL=C\n"
"export LC_ALL\n"
"\n"
"TARGET_MOUNT=\n"
"PART_SCRIPT=\n"
"\n"
"note()   { echo \"==> $*\"; }\n"
"detail() { echo \"    $*\"; }\n"
"die()    { echo \"rezzinstall-backend: ERROR: $*\" >&2; exit 1; }\n"
"\n"
"cleanup() {\n"
"    cl_rc=$?\n"
"    trap - EXIT\n"
"    if [ -n \"$TARGET_MOUNT\" ] && [ -d \"$TARGET_MOUNT\" ]; then\n"
"        for cl_m in boot/efi sys/firmware/efi/efivars dev/pts dev sys proc mnt/disk; do\n"
"            umount -f \"$TARGET_MOUNT/$cl_m\" 2>/dev/null || true\n"
"        done\n"
"        umount -f \"$TARGET_MOUNT\" 2>/dev/null || true\n"
"        rmdir \"$TARGET_MOUNT\" 2>/dev/null || true\n"
"    fi\n"
"    [ -z \"$PART_SCRIPT\" ] || rm -f \"$PART_SCRIPT\"\n"
"    exit \"$cl_rc\"\n"
"}\n"
"trap cleanup EXIT\n"
"# The GUI sends SIGTERM to the whole process group when the user aborts.\n"
"trap 'exit 1' INT TERM HUP\n"
"\n"
"[ \"$(id -u)\" = \"0\" ] || die \"must be run as root\"\n"
"\n"
"# ---------------------------------------------------------------------\n"
"# Input: environment + stdin\n"
"# ---------------------------------------------------------------------\n"
"IFS= read -r CFG_ROOT_PASS || die \"root password was not received\"\n"
"IFS= read -r CFG_USER_PASS || die \"user password was not received\"\n"
"\n"
": \"${INSTALL_MODE:?INSTALL_MODE is not set}\"\n"
": \"${CFG_HOSTNAME:?CFG_HOSTNAME is not set}\"\n"
": \"${CFG_USERNAME:?CFG_USERNAME is not set}\"\n"
": \"${CFG_KEYMAP:?CFG_KEYMAP is not set}\"\n"
": \"${CFG_FONT:?CFG_FONT is not set}\"\n"
"CFG_KEYMAP_OPT=${CFG_KEYMAP_OPT:-}\n"
"CHOSEN_DISK=${CHOSEN_DISK:-}\n"
"MANUAL_ROOT=${MANUAL_ROOT:-}\n"
"MANUAL_DATA=${MANUAL_DATA:-NONE}\n"
"DATA_SECTORS=${DATA_SECTORS:-0}\n"
"\n"
"[ -n \"$CFG_ROOT_PASS\" ] || die \"empty root password\"\n"
"[ -n \"$CFG_USER_PASS\" ] || die \"empty user password\"\n"
"\n"
"case \"$INSTALL_MODE\" in auto|manual) ;; *) die \"invalid INSTALL_MODE\" ;; esac\n"
"\n"
"# Strict validation: these values end up in passwd/group/hosts/grub.cfg.\n"
"case \"$CFG_HOSTNAME\" in\n"
"    ''|-*|*-|*[!A-Za-z0-9-]*) die \"invalid hostname\" ;;\n"
"esac\n"
"[ \"${#CFG_HOSTNAME}\" -le 63 ] || die \"hostname too long\"\n"
"\n"
"case \"$CFG_USERNAME\" in\n"
"    ''|[!a-z_]*|*[!a-z0-9_-]*) die \"invalid username\" ;;\n"
"esac\n"
"[ \"${#CFG_USERNAME}\" -le 32 ] || die \"username too long\"\n"
"case \"$CFG_USERNAME\" in\n"
"    root|nobody|messagebus|wheel|sudo|audio|video|input|netdev) die \"reserved username\" ;;\n"
"esac\n"
"\n"
"case \"$CFG_KEYMAP\" in us|us,ru) ;; *) die \"invalid keymap\" ;; esac\n"
"case \"$CFG_KEYMAP_OPT\" in *[!A-Za-z0-9_:,]*) die \"invalid keymap options\" ;; esac\n"
"case \"$CFG_FONT\" in TER16x32|SUN12x22|8x16) ;; *) die \"invalid font\" ;; esac\n"
"case \"$DATA_SECTORS\" in ''|*[!0-9]*) die \"invalid DATA_SECTORS\" ;; esac\n"
"\n"
"# Kernel (fbcon) font names differ from the console font names for plain 8x16.\n"
"FBFONT=$CFG_FONT\n"
"[ \"$FBFONT\" != \"8x16\" ] || FBFONT=VGA8x16\n"
"\n"
"check_dev_path() {\n"
"    case \"$1\" in\n"
"        /dev/*[!A-Za-z0-9/_.-]*|/dev/*..*) return 1 ;;\n"
"        /dev/?*) return 0 ;;\n"
"        *) return 1 ;;\n"
"    esac\n"
"}\n"
"\n"
"is_disk() { [ -e \"/sys/block/$(basename \"$1\")\" ]; }\n"
"is_part() { [ -e \"/sys/class/block/$(basename \"$1\")/partition\" ]; }\n"
"\n"
"parent_disk() {\n"
"    pd_p=$(readlink -f \"/sys/class/block/$(basename \"$1\")\") || return 1\n"
"    echo \"/dev/$(basename \"$(dirname \"$pd_p\")\")\"\n"
"}\n"
"\n"
"disk_parts() {\n"
"    dp_d=$(basename \"$1\")\n"
"    for dp_s in /sys/class/block/\"$dp_d\"/\"$dp_d\"*; do\n"
"        [ -e \"$dp_s/partition\" ] || continue\n"
"        echo \"/dev/$(basename \"$dp_s\")\"\n"
"    done\n"
"}\n"
"\n"
"# Succeeds when the device holds the running system or the live data partition.\n"
"is_protected() {\n"
"    awk -v d=\"$1\" '$1==d && ($2==\"/\" || $2==\"/boot\" || $2==\"/usr\" || $2==\"/var\" || $2==\"/home\" || $2==\"/mnt/disk\") {f=1} END{exit !f}' /proc/mounts\n"
"}\n"
"\n"
"is_mounted() {\n"
"    awk -v d=\"$1\" '$1==d {f=1} END{exit !f}' /proc/mounts\n"
"}\n"
"\n"
"unmount_dev() {\n"
"    swapoff \"$1\" 2>/dev/null || true\n"
"    for um_m in $(awk -v d=\"$1\" '$1==d {print $2}' /proc/mounts | sort -r); do\n"
"        umount -f \"$um_m\" 2>/dev/null || true\n"
"    done\n"
"    if is_mounted \"$1\"; then die \"$1 is still mounted and cannot be unmounted\"; fi\n"
"}\n"
"\n"
"if [ \"$INSTALL_MODE\" = \"auto\" ]; then\n"
"    check_dev_path \"$CHOSEN_DISK\" || die \"invalid disk path\"\n"
"    [ -b \"$CHOSEN_DISK\" ] || die \"$CHOSEN_DISK is not a block device\"\n"
"    is_disk \"$CHOSEN_DISK\" || die \"$CHOSEN_DISK is not a whole disk\"\n"
"    HAVE_DATA=1\n"
"else\n"
"    check_dev_path \"$MANUAL_ROOT\" || die \"invalid root partition path\"\n"
"    [ -b \"$MANUAL_ROOT\" ] || die \"$MANUAL_ROOT is not a block device\"\n"
"    is_part \"$MANUAL_ROOT\" || die \"$MANUAL_ROOT is not a partition\"\n"
"    [ -n \"$MANUAL_DATA\" ] || MANUAL_DATA=NONE\n"
"    if [ \"$MANUAL_DATA\" != \"NONE\" ]; then\n"
"        check_dev_path \"$MANUAL_DATA\" || die \"invalid data partition path\"\n"
"        [ -b \"$MANUAL_DATA\" ] || die \"$MANUAL_DATA is not a block device\"\n"
"        is_part \"$MANUAL_DATA\" || die \"$MANUAL_DATA is not a partition\"\n"
"        [ \"$MANUAL_DATA\" != \"$MANUAL_ROOT\" ] || die \"root and data partitions must be different\"\n"
"        HAVE_DATA=1\n"
"    else\n"
"        HAVE_DATA=0\n"
"    fi\n"
"fi\n"
"\n"
"missing=\n"
"for cmd in cp dd sync grub-install mkfs.ext4 blkid mount umount chroot awk sed tr readlink mktemp basename dirname; do\n"
"    command -v \"$cmd\" >/dev/null 2>&1 || missing=\"$missing $cmd\"\n"
"done\n"
"[ \"$INSTALL_MODE\" != \"auto\" ] || command -v sfdisk >/dev/null 2>&1 || missing=\"$missing sfdisk\"\n"
"[ -z \"$missing\" ] || die \"missing essential tools:$missing\"\n"
"\n"
"if [ -d /sys/firmware/efi ]; then FW=uefi; else FW=bios; fi\n"
"note \"Firmware: $FW\"\n"
"if [ \"$FW\" = \"uefi\" ]; then\n"
"    command -v mkdosfs >/dev/null 2>&1 || die \"missing mkdosfs (required for UEFI install)\"\n"
"fi\n"
"\n"
"HASH_CMD=\n"
"if command -v cryptpw >/dev/null 2>&1; then HASH_CMD=cryptpw\n"
"elif command -v mkpasswd >/dev/null 2>&1; then HASH_CMD=mkpasswd\n"
"elif command -v openssl >/dev/null 2>&1 && openssl passwd -6 x >/dev/null 2>&1; then HASH_CMD=openssl\n"
"else die \"no password hashing tool found\"\n"
"fi\n"
"\n"
"# The password goes through stdin only (never on a command line), and only a\n"
"# real SHA-512 crypt hash is accepted (no silent fallback to weak DES).\n"
"hash_password() {\n"
"    hp_out=\n"
"    case \"$HASH_CMD\" in\n"
"        cryptpw)\n"
"            hp_out=$(printf '%s\\n' \"$1\" | cryptpw -P 0 -m sha512 2>/dev/null) || hp_out= ;;\n"
"        mkpasswd)\n"
"            hp_out=$(printf '%s\\n' \"$1\" | mkpasswd -m sha-512 -s 2>/dev/null) ||\n"
"            hp_out=$(printf '%s\\n' \"$1\" | mkpasswd -P 0 -m sha512 2>/dev/null) || hp_out= ;;\n"
"        openssl)\n"
"            hp_out=$(printf '%s\\n' \"$1\" | openssl passwd -6 -stdin 2>/dev/null) || hp_out= ;;\n"
"    esac\n"
"    case \"$hp_out\" in\n"
"        '$6$'*) printf '%s\\n' \"$hp_out\" ;;\n"
"        *) return 1 ;;\n"
"    esac\n"
"}\n"
"\n"
"# ---------------------------------------------------------------------\n"
"# Safety checks: never touch the running system\n"
"# ---------------------------------------------------------------------\n"
"if [ \"$INSTALL_MODE\" = \"auto\" ]; then\n"
"    for chk in \"$CHOSEN_DISK\" $(disk_parts \"$CHOSEN_DISK\"); do\n"
"        if is_protected \"$chk\"; then\n"
"            die \"$chk is used by the running system. Install from bootable media instead.\"\n"
"        fi\n"
"    done\n"
"else\n"
"    for chk in \"$MANUAL_ROOT\" \"$MANUAL_DATA\"; do\n"
"        [ \"$chk\" != \"NONE\" ] || continue\n"
"        if is_protected \"$chk\"; then\n"
"            die \"$chk is used by the running system. Install from bootable media instead.\"\n"
"        fi\n"
"    done\n"
"fi\n"
"\n"
"blkid_tag() {\n"
"    val=$(blkid -o value -s \"$1\" \"$2\" 2>/dev/null | head -n1) || val=\n"
"    case \"$val\" in\n"
"        *:*|*\" \"*)\n"
"            val=$(blkid \"$2\" 2>/dev/null | sed -n \"s/.*[[:space:]]$1=\\\"\\\\([^\\\"]*\\\\)\\\".*/\\\\1/p\" | head -n1)\n"
"            ;;\n"
"    esac\n"
"    echo \"$val\"\n"
"}\n"
"ESP_GUID=c12a7328-f81f-11d2-ba4b-00a0c93ec93b\n"
"part_type() {\n"
"    pt_t=$(blkid_tag PART_ENTRY_TYPE \"$1\" | tr 'A-Z' 'a-z') || pt_t=\n"
"    if [ -z \"$pt_t\" ] && command -v sfdisk >/dev/null 2>&1; then\n"
"        pt_d=$(parent_disk \"$1\" 2>/dev/null) || pt_d=\n"
"        if [ -n \"$pt_d\" ]; then\n"
"            pt_t=$(sfdisk -d \"$pt_d\" 2>/dev/null | awk -v d=\"$1\" '$1 == d { for (i = 1; i <= NF; i++) if ($i ~ /^type=/) { sub(\"type=\", \"\", $i); sub(\",\", \"\", $i); print tolower($i); exit } }') || pt_t=\n"
"        fi\n"
"    fi\n"
"    echo \"$pt_t\"\n"
"}\n"
"\n"
"if [ \"$INSTALL_MODE\" = \"manual\" ]; then\n"
"    CHOSEN_DISK=$(parent_disk \"$MANUAL_ROOT\") || die \"cannot determine the disk of $MANUAL_ROOT\"\n"
"    for chk in \"$MANUAL_ROOT\" \"$MANUAL_DATA\"; do\n"
"        [ \"$chk\" != \"NONE\" ] || continue\n"
"        chk_t=$(part_type \"$chk\")\n"
"        if [ \"$chk_t\" = \"$ESP_GUID\" ] || [ \"$chk_t\" = \"ef\" ]; then\n"
"            die \"$chk is an EFI System Partition; refusing to format it\"\n"
"        fi\n"
"    done\n"
"fi\n"
"\n"
"# ---------------------------------------------------------------------\n"
"# Auto mode: compute layout\n"
"# ---------------------------------------------------------------------\n"
"if [ \"$INSTALL_MODE\" = \"auto\" ]; then\n"
"    TOTAL_SECTORS=$(cat \"/sys/block/$(basename \"$CHOSEN_DISK\")/size\" 2>/dev/null || echo 0)\n"
"    [ \"$TOTAL_SECTORS\" -gt 0 ] 2>/dev/null || die \"cannot read size of $CHOSEN_DISK\"\n"
"\n"
"    if [ \"$FW\" = \"uefi\" ]; then\n"
"        ESP_SECTORS=524288\n"
"        USED=$((ESP_SECTORS + 2048))\n"
"    else\n"
"        ESP_SECTORS=0\n"
"        USED=2048\n"
"    fi\n"
"    AVAILABLE=$((TOTAL_SECTORS - USED))\n"
"    [ \"$AVAILABLE\" -gt 0 ] || die \"disk is too small\"\n"
"    [ \"$DATA_SECTORS\" -gt 0 ] || DATA_SECTORS=$((AVAILABLE / 2))\n"
"    SAFETY_SECTORS=2048\n"
"    [ \"$((DATA_SECTORS + SAFETY_SECTORS))\" -lt \"$AVAILABLE\" ] || die \"data partition is too large\"\n"
"    ROOT_SECTORS=$((AVAILABLE - DATA_SECTORS - SAFETY_SECTORS))\n"
"    [ \"$ROOT_SECTORS\" -ge $((2 * 2097152)) ] || die \"root partition would be < 2 GB; shrink the data partition\"\n"
"fi\n"
"\n"
"case \"$CHOSEN_DISK\" in\n"
"    *[0-9]) SEP=p ;;\n"
"    *)      SEP= ;;\n"
"esac\n"
"\n"
"# ---------------------------------------------------------------------\n"
"note \"[1/9] Unmounting anything currently using target devices\"\n"
"if [ \"$INSTALL_MODE\" = \"auto\" ]; then\n"
"    for p in $(disk_parts \"$CHOSEN_DISK\") \"$CHOSEN_DISK\"; do\n"
"        unmount_dev \"$p\"\n"
"    done\n"
"else\n"
"    unmount_dev \"$MANUAL_ROOT\"\n"
"    [ \"$MANUAL_DATA\" = \"NONE\" ] || unmount_dev \"$MANUAL_DATA\"\n"
"fi\n"
"TARGET_MOUNT=$(mktemp -d /run/rezz-target.XXXXXX) || die \"cannot create mount point\"\n"
"\n"
"if [ \"$INSTALL_MODE\" = \"auto\" ]; then\n"
"    note \"[2/9] Writing partition table to $CHOSEN_DISK\"\n"
"    if command -v wipefs >/dev/null 2>&1; then\n"
"        wipefs -a -f \"$CHOSEN_DISK\" >/dev/null 2>&1 || true\n"
"    fi\n"
"    # Clear both the start and the end (backup GPT header) of the disk.\n"
"    dd if=/dev/zero of=\"$CHOSEN_DISK\" bs=512 count=2048 conv=notrunc 2>/dev/null || true\n"
"    dd if=/dev/zero of=\"$CHOSEN_DISK\" bs=512 seek=$((TOTAL_SECTORS - 2048)) count=2048 conv=notrunc 2>/dev/null || true\n"
"    sync\n"
"    PART_SCRIPT=$(mktemp /run/rezz-part.XXXXXX) || die \"cannot create temp file\"\n"
"    if [ \"$FW\" = \"uefi\" ]; then\n"
"        cat > \"$PART_SCRIPT\" <<EOF\n"
"label: gpt\n"
"name=esp, size=$ESP_SECTORS, type=U\n"
"name=root, size=$ROOT_SECTORS, type=L\n"
"name=data, type=L\n"
"EOF\n"
"    else\n"
"        cat > \"$PART_SCRIPT\" <<EOF\n"
"label: dos\n"
"start=2048, size=$ROOT_SECTORS, type=83, bootable\n"
"type=83\n"
"EOF\n"
"    fi\n"
"    if ! SFD_OUT=$(sfdisk -f \"$CHOSEN_DISK\" < \"$PART_SCRIPT\" 2>&1); then\n"
"        echo \"$SFD_OUT\" >&2; die \"partitioning failed\"\n"
"    fi\n"
"    sync\n"
"    blockdev --rereadpt \"$CHOSEN_DISK\" 2>/dev/null || true\n"
"    sleep 1\n"
"    timeout 5 udevadm settle 2>/dev/null || true\n"
"\n"
"    if [ \"$FW\" = \"uefi\" ]; then\n"
"        ESP_PART=\"${CHOSEN_DISK}${SEP}1\"\n"
"        ROOT_PART=\"${CHOSEN_DISK}${SEP}2\"\n"
"        DATA_PART=\"${CHOSEN_DISK}${SEP}3\"\n"
"    else\n"
"        ROOT_PART=\"${CHOSEN_DISK}${SEP}1\"\n"
"        DATA_PART=\"${CHOSEN_DISK}${SEP}2\"\n"
"    fi\n"
"else\n"
"    note \"[2/9] Using manual partitions\"\n"
"    ROOT_PART=\"$MANUAL_ROOT\"\n"
"    DATA_PART=\"$MANUAL_DATA\"\n"
"fi\n"
"\n"
"wait_ready() {\n"
"    wr_i=0\n"
"    while [ \"$wr_i\" -lt 15 ]; do\n"
"        if [ -b \"$1\" ]; then\n"
"            wr_sz=$(cat \"/sys/class/block/$(basename \"$1\")/size\" 2>/dev/null || echo 0)\n"
"            [ \"$wr_sz\" -gt 0 ] 2>/dev/null && return 0\n"
"        fi\n"
"        sleep 1\n"
"        wr_i=$((wr_i + 1))\n"
"    done\n"
"    die \"partition $1 never became ready\"\n"
"}\n"
"wait_ready \"$ROOT_PART\"\n"
"if [ \"$HAVE_DATA\" = \"1\" ]; then wait_ready \"$DATA_PART\"; fi\n"
"if [ \"$INSTALL_MODE\" = \"auto\" ] && [ \"$FW\" = \"uefi\" ]; then wait_ready \"$ESP_PART\"; fi\n"
"\n"
"note \"[3/9] Creating filesystems\"\n"
"if ! MKFS_OUT=$(mkfs.ext4 -F -L REZZOS_ROOT \"$ROOT_PART\" 2>&1); then\n"
"    echo \"$MKFS_OUT\" >&2; die \"mkfs.ext4 on $ROOT_PART\"\n"
"fi\n"
"if [ \"$HAVE_DATA\" = \"1\" ]; then\n"
"    if ! MKFS_OUT=$(mkfs.ext4 -F -L REZZOS_DATA \"$DATA_PART\" 2>&1); then\n"
"        echo \"$MKFS_OUT\" >&2; die \"mkfs.ext4 on $DATA_PART\"\n"
"    fi\n"
"fi\n"
"if [ \"$INSTALL_MODE\" = \"auto\" ] && [ \"$FW\" = \"uefi\" ]; then\n"
"    if ! MKFS_OUT=$(mkdosfs -n REZZOS_EFI -F32 \"$ESP_PART\" 2>&1); then\n"
"        echo \"$MKFS_OUT\" >&2; die \"mkdosfs on $ESP_PART\"\n"
"    fi\n"
"fi\n"
"\n"
"note \"[4/9] Mounting target filesystems\"\n"
"mount -t ext4 \"$ROOT_PART\" \"$TARGET_MOUNT\" || die \"mount $ROOT_PART\"\n"
"if [ \"$HAVE_DATA\" = \"1\" ]; then\n"
"    mkdir -p \"$TARGET_MOUNT/mnt/disk\"\n"
"    mount -t ext4 \"$DATA_PART\" \"$TARGET_MOUNT/mnt/disk\" || die \"mount $DATA_PART\"\n"
"fi\n"
"if [ \"$FW\" = \"uefi\" ]; then\n"
"    if [ \"$INSTALL_MODE\" = \"manual\" ]; then\n"
"        ESP_PART=\n"
"        for p in $(disk_parts \"$CHOSEN_DISK\"); do\n"
"            pt=$(part_type \"$p\")\n"
"            if [ \"$pt\" = \"$ESP_GUID\" ] || [ \"$pt\" = \"ef\" ]; then ESP_PART=$p; break; fi\n"
"        done\n"
"        if [ -z \"$ESP_PART\" ]; then\n"
"            for p in $(disk_parts \"$CHOSEN_DISK\"); do\n"
"                if [ \"$(blkid_tag TYPE \"$p\")\" = \"vfat\" ]; then ESP_PART=$p; break; fi\n"
"            done\n"
"        fi\n"
"        [ -n \"$ESP_PART\" ] || die \"no EFI System Partition on $CHOSEN_DISK: create a ~512 MB partition of type EFI System first\"\n"
"        detail \"ESP: $ESP_PART\"\n"
"        if [ -z \"$(blkid_tag TYPE \"$ESP_PART\")\" ]; then\n"
"            detail \"ESP has no filesystem, formatting as FAT32\"\n"
"            mkdosfs -n REZZOS_EFI -F32 \"$ESP_PART\" >/dev/null 2>&1 || die \"mkdosfs on $ESP_PART\"\n"
"        fi\n"
"    fi\n"
"    mkdir -p \"$TARGET_MOUNT/boot/efi\"\n"
"    mount -t vfat \"$ESP_PART\" \"$TARGET_MOUNT/boot/efi\" || die \"mount $ESP_PART\"\n"
"fi\n"
"\n"
"note \"[5/9] Copying system files to target\"\n"
"for dir in bin sbin usr etc lib lib64 var root home opt; do\n"
"    [ -e \"/$dir\" ] || continue\n"
"    detail \"cp -a /$dir\"\n"
"    cp -a \"/$dir\" \"$TARGET_MOUNT/\" || die \"copy /$dir\"\n"
"done\n"
"# /boot is copied entry by entry: the live /boot/efi must not be copied onto the FAT ESP.\n"
"mkdir -p \"$TARGET_MOUNT/boot\"\n"
"detail \"cp -a /boot\"\n"
"for f in /boot/*; do\n"
"    [ -e \"$f\" ] || continue\n"
"    [ \"$f\" != \"/boot/efi\" ] || continue\n"
"    cp -a \"$f\" \"$TARGET_MOUNT/boot/\" || die \"copy $f\"\n"
"done\n"
"mkdir -p \"$TARGET_MOUNT/dev\" \"$TARGET_MOUNT/proc\" \"$TARGET_MOUNT/sys\"\n"
"mkdir -p \"$TARGET_MOUNT/run\" \"$TARGET_MOUNT/tmp\" \"$TARGET_MOUNT/mnt/disk\"\n"
"mkdir -p \"$TARGET_MOUNT/var/log\" \"$TARGET_MOUNT/mnt/disk/packages\"\n"
"mkdir -p \"$TARGET_MOUNT/mnt/disk/services\"\n"
"chmod 1777 \"$TARGET_MOUNT/tmp\"\n"
"\n"
"if [ -f /init ]; then\n"
"    cp -f /init \"$TARGET_MOUNT/init\"\n"
"    chmod +x \"$TARGET_MOUNT/init\"\n"
"fi\n"
"\n"
"if [ -x /usr/bin/glib-compile-schemas ] && [ -d \"$TARGET_MOUNT/usr/share/glib-2.0/schemas\" ]; then\n"
"    glib-compile-schemas \"$TARGET_MOUNT/usr/share/glib-2.0/schemas\" >/dev/null 2>&1 || true\n"
"fi\n"
"PIXBUF_DIR=\"$TARGET_MOUNT/usr/lib/gdk-pixbuf-2.0/2.10.0\"\n"
"if [ -x /usr/bin/gdk-pixbuf-query-loaders ] && [ -d \"$PIXBUF_DIR\" ]; then\n"
"    # Write to a temp file first: never leave an empty loaders.cache behind.\n"
"    if gdk-pixbuf-query-loaders > \"$PIXBUF_DIR/loaders.cache.new\" 2>/dev/null; then\n"
"        mv -f \"$PIXBUF_DIR/loaders.cache.new\" \"$PIXBUF_DIR/loaders.cache\"\n"
"    else\n"
"        rm -f \"$PIXBUF_DIR/loaders.cache.new\"\n"
"    fi\n"
"fi\n"
"\n"
"note \"[6/9] Configuring system, users and localization\"\n"
"rm -f \"$TARGET_MOUNT/usr/bin/rezzinstall\" \"$TARGET_MOUNT/usr/bin/installer\" \"$TARGET_MOUNT/usr/bin/install-rezzos\" \"$TARGET_MOUNT/sbin/rezzinstall\" \"$TARGET_MOUNT/usr/share/applications/rezzinstall.desktop\"\n"
"echo \"$CFG_HOSTNAME\" > \"$TARGET_MOUNT/etc/hostname\"\n"
"cat > \"$TARGET_MOUNT/etc/hosts\" <<EOF\n"
"127.0.0.1   localhost $CFG_HOSTNAME\n"
"::1         localhost ip6-localhost ip6-loopback\n"
"EOF\n"
"\n"
"echo \"FONT=$CFG_FONT\" > \"$TARGET_MOUNT/etc/font.conf\"\n"
"cat > \"$TARGET_MOUNT/etc/keymap.conf\" <<EOF\n"
"LAYOUT=\"$CFG_KEYMAP\"\n"
"TOGGLE=\"$CFG_KEYMAP_OPT\"\n"
"EOF\n"
"\n"
"cat > \"$TARGET_MOUNT/etc/passwd\" <<EOF\n"
"root:x:0:0:root:/root:/bin/bash\n"
"$CFG_USERNAME:x:1000:1000:$CFG_USERNAME:/home/$CFG_USERNAME:/bin/bash\n"
"messagebus:x:101:101:messagebus:/nonexistent:/bin/false\n"
"nobody:x:65534:65534:nobody:/:/sbin/nologin\n"
"EOF\n"
"\n"
"cat > \"$TARGET_MOUNT/etc/group\" <<EOF\n"
"root:x:0:root\n"
"wheel:x:10:root,$CFG_USERNAME\n"
"sudo:x:27:root,$CFG_USERNAME\n"
"audio:x:29:$CFG_USERNAME\n"
"video:x:44:$CFG_USERNAME\n"
"input:x:107:$CFG_USERNAME\n"
"messagebus:x:101:\n"
"netdev:x:102:$CFG_USERNAME\n"
"$CFG_USERNAME:x:1000:\n"
"nobody:x:65534:\n"
"EOF\n"
"chmod 0644 \"$TARGET_MOUNT/etc/passwd\" \"$TARGET_MOUNT/etc/group\"\n"
"\n"
"ROOT_HASH=$(hash_password \"$CFG_ROOT_PASS\") || die \"cannot hash the root password (SHA-512 required)\"\n"
"USER_HASH=$(hash_password \"$CFG_USER_PASS\") || die \"cannot hash the user password (SHA-512 required)\"\n"
"CFG_ROOT_PASS=\n"
"CFG_USER_PASS=\n"
"PWD_DAYS=$(( $(date +%s) / 86400 ))\n"
"\n"
"# The file is created already private (umask 077): no window where it is world-readable.\n"
"(\n"
"    umask 077\n"
"    cat > \"$TARGET_MOUNT/etc/shadow\" <<EOF\n"
"root:$ROOT_HASH:$PWD_DAYS:0:99999:7:::\n"
"$CFG_USERNAME:$USER_HASH:$PWD_DAYS:0:99999:7:::\n"
"messagebus:*:$PWD_DAYS:0:99999:7:::\n"
"nobody:*:$PWD_DAYS:0:99999:7:::\n"
"EOF\n"
")\n"
"chmod 0600 \"$TARGET_MOUNT/etc/shadow\"\n"
"ROOT_HASH=\n"
"USER_HASH=\n"
"\n"
"mkdir -p \"$TARGET_MOUNT/home/$CFG_USERNAME\"\n"
"if [ -d \"$TARGET_MOUNT/etc/skel\" ]; then\n"
"    cp -a \"$TARGET_MOUNT/etc/skel/.\" \"$TARGET_MOUNT/home/$CFG_USERNAME/\" 2>/dev/null || true\n"
"fi\n"
"chown -R 1000:1000 \"$TARGET_MOUNT/home/$CFG_USERNAME\" 2>/dev/null || true\n"
"chmod 755 \"$TARGET_MOUNT/home/$CFG_USERNAME\"\n"
"\n"
"ROOT_ID=$(blkid_tag PARTUUID \"$ROOT_PART\" | tr 'A-Z' 'a-z') || ROOT_ID=\n"
"case \"$ROOT_ID\" in\n"
"    [0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]-[0-9][0-9]) ;;\n"
"    [0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]) ;;\n"
"    *) ROOT_ID= ;;\n"
"esac\n"
"if [ -z \"$ROOT_ID\" ] && command -v sfdisk >/dev/null 2>&1; then\n"
"    ROOT_ID=$(sfdisk -d \"$CHOSEN_DISK\" 2>/dev/null | awk -v d=\"$ROOT_PART\" '$1 == d { for (i = 1; i <= NF; i++) if ($i ~ /^uuid=/) { sub(\"uuid=\", \"\", $i); sub(\",\", \"\", $i); print tolower($i); exit } }') || ROOT_ID=\n"
"fi\n"
"if [ -z \"$ROOT_ID\" ]; then\n"
"    HEX=$(dd if=\"$CHOSEN_DISK\" bs=1 skip=440 count=4 2>/dev/null | od -An -tx1 | tr -d '[:space:]')\n"
"    PNUM=$(cat \"/sys/class/block/$(basename \"$ROOT_PART\")/partition\" 2>/dev/null || true)\n"
"    if [ \"${#HEX}\" -eq 8 ] && [ \"$HEX\" != \"00000000\" ] && [ -n \"$PNUM\" ]; then\n"
"        ROOT_ID=$(echo \"$HEX\" | awk -v n=\"$PNUM\" '{ printf \"%s%s%s%s-%02d\", substr($0,7,2), substr($0,5,2), substr($0,3,2), substr($0,1,2), n }')\n"
"    fi\n"
"fi\n"
"[ -n \"$ROOT_ID\" ] || die \"cannot determine PARTUUID of $ROOT_PART\"\n"
"\n"
"cat > \"$TARGET_MOUNT/etc/fstab\" <<EOF\n"
"PARTUUID=$ROOT_ID  /         ext4  rw,noatime   0 1\n"
"EOF\n"
"if [ \"$HAVE_DATA\" = \"1\" ]; then\n"
"    DATA_UUID=$(blkid_tag UUID \"$DATA_PART\") || DATA_UUID=\n"
"    [ -n \"$DATA_UUID\" ] || die \"cannot determine UUID of $DATA_PART\"\n"
"    echo \"UUID=$DATA_UUID    /mnt/disk ext4  rw,noatime   0 2\" >> \"$TARGET_MOUNT/etc/fstab\"\n"
"fi\n"
"\n"
"mount_virtual() {\n"
"    mkdir -p \"$TARGET_MOUNT/dev\" \"$TARGET_MOUNT/proc\" \"$TARGET_MOUNT/sys\"\n"
"    mount -t devtmpfs devtmpfs \"$TARGET_MOUNT/dev\" 2>/dev/null || mount --bind /dev \"$TARGET_MOUNT/dev\" || die \"cannot mount /dev into target\"\n"
"    mount -t proc proc \"$TARGET_MOUNT/proc\" || die \"cannot mount /proc into target\"\n"
"    mount -t sysfs sysfs \"$TARGET_MOUNT/sys\" || die \"cannot mount /sys into target\"\n"
"}\n"
"umount_virtual() {\n"
"    umount \"$TARGET_MOUNT/sys/firmware/efi/efivars\" 2>/dev/null || true\n"
"    umount \"$TARGET_MOUNT/sys\" 2>/dev/null || true\n"
"    umount \"$TARGET_MOUNT/proc\" 2>/dev/null || true\n"
"    umount \"$TARGET_MOUNT/dev/pts\" 2>/dev/null || true\n"
"    umount \"$TARGET_MOUNT/dev\" 2>/dev/null || true\n"
"}\n"
"\n"
"note \"[7/9] Installing GRUB ($FW)\"\n"
"mkdir -p \"$TARGET_MOUNT/boot/grub\"\n"
"cat > \"$TARGET_MOUNT/boot/grub/grub.cfg\" <<EOF\n"
"set default=0\n"
"set timeout=5\n"
"\n"
"menuentry \"RezzOS Linux\" {\n"
"    linux /boot/bzImage root=PARTUUID=$ROOT_ID rw init=/init quiet loglevel=3 console=ttyS0,115200n8 console=tty0 fbcon=font:$FBFONT random.trust_cpu=on rootwait\n"
"}\n"
"EOF\n"
"\n"
"if [ \"$INSTALL_MODE\" = \"manual\" ] && command -v os-prober >/dev/null 2>&1; then\n"
"    note \"Searching for other operating systems (dual-boot)\"\n"
"    mount_virtual\n"
"    mkdir -p \"$TARGET_MOUNT/etc/default\"\n"
"    echo \"GRUB_DISABLE_OS_PROBER=false\" >> \"$TARGET_MOUNT/etc/default/grub\"\n"
"    # Generate into a separate file and APPEND it: grub-mkconfig would otherwise\n"
"    # overwrite our grub.cfg and drop the RezzOS entry (the kernel is /boot/bzImage).\n"
"    if chroot \"$TARGET_MOUNT\" grub-mkconfig -o /boot/grub/grub.cfg.os >/dev/null 2>&1 \\\n"
"       && [ -s \"$TARGET_MOUNT/boot/grub/grub.cfg.os\" ]; then\n"
"        cat \"$TARGET_MOUNT/boot/grub/grub.cfg.os\" >> \"$TARGET_MOUNT/boot/grub/grub.cfg\"\n"
"        detail \"Entries for other systems were appended to the boot menu\"\n"
"    else\n"
"        detail \"grub-mkconfig failed: other systems were NOT added to the boot menu\"\n"
"    fi\n"
"    rm -f \"$TARGET_MOUNT/boot/grub/grub.cfg.os\"\n"
"    umount_virtual\n"
"fi\n"
"\n"
"mount_virtual\n"
"\n"
"# grub-install runs INSIDE the target (chroot): the host path of the target\n"
"# mount confuses GRUB's mountinfo-based device detection on a live system.\n"
"GOUT=\n"
"if [ \"$FW\" = \"bios\" ]; then\n"
"    if ! GOUT=$(chroot \"$TARGET_MOUNT\" grub-install --boot-directory=/boot --target=i386-pc \"$CHOSEN_DISK\" 2>&1); then\n"
"        echo \"$GOUT\" >&2; die \"grub-install (BIOS)\"\n"
"    fi\n"
"else\n"
"    [ -d \"$TARGET_MOUNT/boot/efi\" ] || die \"EFI directory missing in target\"\n"
"    if [ \"$INSTALL_MODE\" = \"manual\" ]; then\n"
"        # Dual-boot: never touch other systems' boot files. Back up the ESP and\n"
"        # install GRUB into its own EFI/RezzOS directory (no --removable).\n"
"        mkdir -p \"$TARGET_MOUNT/root/esp-backup\"\n"
"        cp -a \"$TARGET_MOUNT/boot/efi/.\" \"$TARGET_MOUNT/root/esp-backup/\" 2>/dev/null || true\n"
"        detail \"EFI partition backed up to /root/esp-backup\"\n"
"        mount -t efivarfs efivarfs \"$TARGET_MOUNT/sys/firmware/efi/efivars\" 2>/dev/null || true\n"
"        if ! GOUT=$(chroot \"$TARGET_MOUNT\" grub-install --boot-directory=/boot --efi-directory=/boot/efi --target=x86_64-efi --bootloader-id=RezzOS 2>&1); then\n"
"            detail \"Could not create a firmware boot entry, installing without it\"\n"
"            if ! GOUT=$(chroot \"$TARGET_MOUNT\" grub-install --boot-directory=/boot --efi-directory=/boot/efi --target=x86_64-efi --bootloader-id=RezzOS --no-nvram 2>&1); then\n"
"                echo \"$GOUT\" >&2; die \"grub-install (UEFI)\"\n"
"            fi\n"
"            detail \"Add EFI/RezzOS/grubx64.efi to the firmware boot menu manually\"\n"
"        fi\n"
"    else\n"
"        if ! GOUT=$(chroot \"$TARGET_MOUNT\" grub-install --boot-directory=/boot --efi-directory=/boot/efi --target=x86_64-efi --removable --no-nvram 2>&1); then\n"
"            echo \"$GOUT\" >&2; die \"grub-install (UEFI)\"\n"
"        fi\n"
"    fi\n"
"fi\n"
"if [ -n \"$GOUT\" ]; then detail \"$GOUT\"; fi\n"
"\n"
"umount_virtual\n"
"\n"
"note \"[8/9] Seeding persistent data partition\"\n"
"DDIR=\"$TARGET_MOUNT/mnt/disk\"\n"
"mkdir -p \"$DDIR/etc\" \"$DDIR/home\" \"$DDIR/packages\" \"$DDIR/services\"\n"
"for f in hostname keymap.conf font.conf passwd group; do\n"
"    cp -f \"$TARGET_MOUNT/etc/$f\" \"$DDIR/etc/$f\" || die \"cannot seed /etc/$f\"\n"
"done\n"
"( umask 077; cp -f \"$TARGET_MOUNT/etc/shadow\" \"$DDIR/etc/shadow\" ) || die \"cannot seed /etc/shadow\"\n"
"chmod 0600 \"$DDIR/etc/shadow\"\n"
"\n"
"note \"[9/9] Verifying installation\"\n"
"[ -s \"$TARGET_MOUNT/boot/bzImage\" ]        || die \"verify: kernel image missing\"\n"
"[ -s \"$TARGET_MOUNT/boot/grub/grub.cfg\" ]  || die \"verify: grub.cfg missing\"\n"
"grep -q \"PARTUUID=$ROOT_ID\" \"$TARGET_MOUNT/boot/grub/grub.cfg\" || die \"verify: wrong root= in grub.cfg\"\n"
"[ -x \"$TARGET_MOUNT/init\" ]                || die \"verify: /init missing or not executable\"\n"
"[ -s \"$TARGET_MOUNT/etc/fstab\" ]           || die \"verify: fstab missing\"\n"
"\n"
"note \"Syncing and unmounting target disk\"\n"
"sync\n"
"if [ \"$FW\" = \"uefi\" ]; then\n"
"    umount \"$TARGET_MOUNT/boot/efi\" 2>/dev/null || detail \"warning: could not unmount the EFI partition\"\n"
"fi\n"
"if [ \"$HAVE_DATA\" = \"1\" ]; then\n"
"    umount \"$TARGET_MOUNT/mnt/disk\" 2>/dev/null || detail \"warning: could not unmount the data partition\"\n"
"fi\n"
"umount \"$TARGET_MOUNT\" 2>/dev/null || detail \"warning: could not unmount the root partition\"\n"
"rmdir \"$TARGET_MOUNT\" 2>/dev/null || true\n"
"\n"
"echo \"\"\n"
"echo \"==============================================================\"\n"
"echo \"        RezzOS has been successfully installed!\"\n"
"echo \"==============================================================\"\n"
"echo \"Installed on: $ROOT_PART (root)\"\n"
"echo \"Hostname:     $CFG_HOSTNAME\"\n"
"echo \"User account: $CFG_USERNAME\"\n"
"echo \"\"\n"
"echo \"You can now remove the installation media and reboot.\"\n"
"\n"
"exit 0\n"
;

/* ====================================================================== */
/* Backend deployment                                                     */
/* ====================================================================== */

#define BACKEND_TMP_PATH "/run/rezzinstall-backend.sh"
static gchar *backend_path = NULL;

static void secure_zero(void *p, size_t n) {
    volatile unsigned char *v = p;
    while (n--) *v++ = 0;
}

static gboolean write_backend_script(GError **err) {
    unlink(BACKEND_TMP_PATH);
    int fd = open(BACKEND_TMP_PATH, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0700);
    if (fd < 0) {
        g_set_error(err, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "cannot create %s: %s", BACKEND_TMP_PATH, g_strerror(errno));
        return FALSE;
    }
    const char *p = backend_script;
    size_t remaining = strlen(backend_script);
    while (remaining > 0) {
        ssize_t n = write(fd, p, remaining);
        if (n < 0) {
            if (errno == EINTR) continue;
            int saved = errno;
            close(fd);
            unlink(BACKEND_TMP_PATH);
            g_set_error(err, G_FILE_ERROR, g_file_error_from_errno(saved),
                        "cannot write %s: %s", BACKEND_TMP_PATH, g_strerror(saved));
            return FALSE;
        }
        p += n;
        remaining -= (size_t)n;
    }
    if (close(fd) != 0) {
        int saved = errno;
        unlink(BACKEND_TMP_PATH);
        g_set_error(err, G_FILE_ERROR, g_file_error_from_errno(saved),
                    "cannot close %s: %s", BACKEND_TMP_PATH, g_strerror(saved));
        return FALSE;
    }
    backend_path = g_strdup(BACKEND_TMP_PATH);
    return TRUE;
}

static void remove_backend_script(void) {
    if (backend_path) {
        unlink(backend_path);
        g_free(backend_path);
        backend_path = NULL;
    }
}

/* ====================================================================== */
/* GUI state                                                              */
/* ====================================================================== */

enum {
    PAGE_WELCOME, PAGE_DISK, PAGE_PARTITION, PAGE_USERS,
    PAGE_LOCALE, PAGE_SUMMARY, PAGE_PROGRESS, N_PAGES
};

static const char *page_names[N_PAGES] = {
    "welcome", "disk", "partition", "users", "locale", "summary", "progress"
};

static GtkWidget *window;
static GtkWidget *stack;
static GtkWidget *back_btn, *next_btn, *install_btn;

static GtkWidget *disk_combo;

static GtkWidget *part_mode_combo;
static GtkWidget *root_part_combo;
static GtkWidget *data_part_combo;
static GtkWidget *data_size_entry;

static GtkWidget *hostname_entry;
static GtkWidget *root_pw1, *root_pw2;
static GtkWidget *username_entry;
static GtkWidget *user_pw1, *user_pw2;

static GtkWidget *keyboard_combo;
static GtkWidget *font_combo;

static GtkWidget *summary_label;
static GtkWidget *confirm_check;

static GtkWidget *progress_view;
static GtkWidget *progress_bar;
static GtkWidget *status_label;
static GtkWidget *reboot_btn, *close_btn;

static GtkTextBuffer *progress_buf = NULL;

static GPid     backend_pid     = 0;
static gboolean install_started = FALSE;
static gboolean install_done    = FALSE;
static gboolean install_ok      = FALSE;
static gboolean quit_after_exit = FALSE;
static gboolean child_exited    = FALSE;
static gboolean child_ok        = FALSE;
static int      open_streams    = 0;
static guint    pulse_timer     = 0;

static int current_page = 0;

static const struct { const char *label; const char *keymap; const char *opt; }
kb_options[] = {
    { "US English only",                     "us",    "" },
    { "US / RU (Alt + Shift) [Recommended]", "us,ru", "grp:alt_shift_toggle,grp_led:scroll" },
    { "US / RU (Caps Lock)",                 "us,ru", "grp:caps_toggle,grp_led:scroll" },
    { "US / RU (Ctrl + Shift)",              "us,ru", "grp:ctrl_shift_toggle,grp_led:scroll" },
};

static const struct { const char *label; const char *value; }
font_options[] = {
    { "TER16x32 (Large, high-DPI readable) [Recommended]", "TER16x32" },
    { "SUN12x22 (Medium crisp font)",                      "SUN12x22" },
    { "8x16 (Classic VGA)",                                "8x16" },
};

#define N_KB   ((int)G_N_ELEMENTS(kb_options))
#define N_FONT ((int)G_N_ELEMENTS(font_options))

/* Disk and partition sizes. Leave 1 MiB at the start and room for the
 * backup GPT / safety margin at the end; keep in sync with backend.sh. */
#define ESP_SECTORS_UEFI 524288ULL
#define ALIGN_SECTORS    2048ULL
#define SAFETY_SECTORS   2048ULL
#define MIN_ROOT_SECTORS (2ULL * 2097152ULL)

/* ====================================================================== */
/* Helpers                                                                */
/* ====================================================================== */

static void show_message(GtkMessageType type, const char *fmt, ...) G_GNUC_PRINTF(2, 3);
static void show_message(GtkMessageType type, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    gchar *msg = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    GtkWidget *dlg = gtk_message_dialog_new(window ? GTK_WINDOW(window) : NULL,
                                            GTK_DIALOG_MODAL | (window ? GTK_DIALOG_DESTROY_WITH_PARENT : 0),
                                            type, GTK_BUTTONS_OK, "%s", msg);
    gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    g_free(msg);
}

static void log_append(const char *text) {
    if (!progress_buf) return;
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(progress_buf, &end);
    gtk_text_buffer_insert(progress_buf, &end, text, -1);
    GtkTextMark *mark = gtk_text_buffer_get_insert(progress_buf);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(progress_view), mark);
}

static void log_fmt(const char *fmt, ...) G_GNUC_PRINTF(1, 2);
static void log_fmt(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    gchar *s = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    log_append(s);
    g_free(s);
}

static int clamp_idx(int idx, int n) { return (idx < 0 || idx >= n) ? 0 : idx; }

/* Parses "20G", "512M", "20 GB", "20GiB". Empty input means "use default" (0). */
static gboolean parse_size_to_sectors(const char *input, guint64 *out, GError **err) {
    *out = 0;
    if (!input) return TRUE;
    gchar *s = g_strdup(input);
    g_strstrip(s);
    if (!*s) { g_free(s); return TRUE; }

    /* g_ascii_strtoull accepts a leading '-' and wraps around: reject it up front. */
    if (!g_ascii_isdigit(*s)) {
        g_set_error_literal(err, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Size must begin with a number.");
        g_free(s); return FALSE;
    }
    errno = 0;
    gchar *end = NULL;
    guint64 n = g_ascii_strtoull(s, &end, 10);
    if (errno == ERANGE) {
        g_set_error_literal(err, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Number is too large.");
        g_free(s); return FALSE;
    }
    while (*end == ' ' || *end == '\t') end++;
    char unit = g_ascii_toupper((guchar)*end);
    if (unit) end++;
    if (unit && (*end == 'i' || *end == 'I')) end++;
    if (*end == 'B' || *end == 'b') end++;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\0') {
        g_set_error_literal(err, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Unexpected trailing characters.");
        g_free(s); return FALSE;
    }
    guint64 mult;
    switch (unit) {
        case 'G': mult = 2097152ULL; break;
        case 'M': mult = 2048ULL;    break;
        case '\0':
            g_set_error_literal(err, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Size needs a unit (G or M).");
            g_free(s); return FALSE;
        default:
            g_set_error_literal(err, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Unknown unit (use G or M).");
            g_free(s); return FALSE;
    }
    if (n == 0) {
        g_set_error_literal(err, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Size must be greater than zero.");
        g_free(s); return FALSE;
    }
    if (n > G_MAXUINT64 / mult) {
        g_set_error_literal(err, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Size is too large.");
        g_free(s); return FALSE;
    }
    *out = n * mult;
    g_free(s);
    return TRUE;
}

static gchar *read_first_line(const char *path) {
    gchar *contents = NULL;
    if (g_file_get_contents(path, &contents, NULL, NULL)) {
        g_strstrip(contents);
        return contents;
    }
    return NULL;
}

static guint64 disk_sectors(const char *dev_name) {
    gchar *path = g_strdup_printf("/sys/block/%s/size", dev_name);
    gchar *s = read_first_line(path);
    g_free(path);
    guint64 sectors = s ? g_ascii_strtoull(s, NULL, 10) : 0;
    g_free(s);
    return sectors;
}

static gchar *disk_size_label(const char *dev_name) {
    gchar *sz = g_format_size(disk_sectors(dev_name) * 512);
    return sz;
}

static gchar *disk_model_label(const char *dev_name) {
    gchar *path = g_strdup_printf("/sys/block/%s/device/model", dev_name);
    gchar *model = read_first_line(path);
    g_free(path);
    if (!model || !*model) { g_free(model); model = g_strdup("Disk"); }
    return model;
}

/* ---- "is this device used by the running system?" -------------------- */

static gboolean is_system_mountpoint(const char *mp) {
    static const char *const protected_mps[] = { "/", "/boot", "/usr", "/var", "/home", "/mnt/disk", NULL };
    for (int i = 0; protected_mps[i]; i++)
        if (strcmp(mp, protected_mps[i]) == 0) return TRUE;
    return FALSE;
}

static gboolean dev_in_use_by_system(const char *dev) {
    gchar *contents = NULL;
    gboolean res = FALSE;
    if (!g_file_get_contents("/proc/mounts", &contents, NULL, NULL)) return FALSE;
    gchar **lines = g_strsplit(contents, "\n", -1);
    for (int i = 0; lines[i] && !res; i++) {
        gchar **f = g_strsplit(lines[i], " ", 3);
        if (f[0] && f[1] && strcmp(f[0], dev) == 0 && is_system_mountpoint(f[1])) res = TRUE;
        g_strfreev(f);
    }
    g_strfreev(lines);
    g_free(contents);
    return res;
}

static gboolean disk_in_use(const char *name) {
    gchar *dev = g_strdup_printf("/dev/%s", name);
    gboolean used = dev_in_use_by_system(dev);
    g_free(dev);
    if (used) return TRUE;

    gchar *dpath = g_strdup_printf("/sys/block/%s", name);
    GDir *d = g_dir_open(dpath, 0, NULL);
    if (d) {
        const gchar *e;
        while (!used && (e = g_dir_read_name(d)) != NULL) {
            if (!g_str_has_prefix(e, name)) continue;
            gchar *pp = g_strdup_printf("%s/%s/partition", dpath, e);
            if (g_file_test(pp, G_FILE_TEST_EXISTS)) {
                gchar *pd = g_strdup_printf("/dev/%s", e);
                used = dev_in_use_by_system(pd);
                g_free(pd);
            }
            g_free(pp);
        }
        g_dir_close(d);
    }
    g_free(dpath);
    return used;
}

static void populate_disks(void) {
    const gchar *prev_id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(disk_combo));
    gchar *prev_keep = prev_id ? g_strdup(prev_id) : NULL;
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(disk_combo));
    GDir *dir = g_dir_open("/sys/block", 0, NULL);
    if (!dir) { g_free(prev_keep); return; }
    const gchar *name;
    int idx = 0, restore = -1;
    while ((name = g_dir_read_name(dir)) != NULL) {
        if (g_str_has_prefix(name, "loop") || g_str_has_prefix(name, "ram") ||
            g_str_has_prefix(name, "zram") || g_str_has_prefix(name, "sr")  ||
            g_str_has_prefix(name, "fd")   || g_str_has_prefix(name, "nbd")) continue;
        if (disk_in_use(name)) continue;   /* never offer the disk we are running from */
        gchar *devpath = g_strdup_printf("/dev/%s", name);
        if (g_file_test(devpath, G_FILE_TEST_EXISTS)) {
            gchar *size  = disk_size_label(name);
            gchar *model = disk_model_label(name);
            gchar *label = g_strdup_printf("%s — %s (%s)", devpath, size, model);
            gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(disk_combo), devpath, label);
            if (prev_keep && g_strcmp0(prev_keep, devpath) == 0) restore = idx;
            idx++;
            g_free(size); g_free(model); g_free(label);
        }
        g_free(devpath);
    }
    g_dir_close(dir);
    gtk_combo_box_set_active(GTK_COMBO_BOX(disk_combo), restore >= 0 ? restore : 0);
    g_free(prev_keep);
}

static void part_probe(const char *dev, gchar **fstype, gchar **label, guint64 *bytes) {
    *fstype = NULL; *label = NULL; *bytes = 0;
    const char *name = strrchr(dev, '/');
    name = name ? name + 1 : dev;
    gchar *p = g_strdup_printf("/sys/class/block/%s/size", name);
    gchar *s = read_first_line(p);
    g_free(p);
    if (s) { *bytes = g_ascii_strtoull(s, NULL, 10) * 512; g_free(s); }
    gchar *out = NULL;
    gchar *argv[] = { (gchar *)"blkid", (gchar *)"-o", (gchar *)"export", (gchar *)dev, NULL };
    if (g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL,
                     NULL, NULL, &out, NULL, NULL, NULL) && out) {
        gchar **ls = g_strsplit(out, "\n", -1);
        for (int i = 0; ls[i]; i++) {
            const char *keys[2] = { "TYPE=", "LABEL=" };
            gchar **dsts[2] = { fstype, label };
            for (int k = 0; k < 2; k++) {
                if (*dsts[k]) continue;
                const char *pos = strstr(ls[i], keys[k]);
                if (!pos || (pos != ls[i] && pos[-1] != ' ' && pos[-1] != '\t')) continue;
                pos += strlen(keys[k]);
                if (*pos == '"') {
                    const char *end = strchr(pos + 1, '"');
                    if (end) *dsts[k] = g_strndup(pos + 1, (gsize)(end - (pos + 1)));
                } else {
                    *dsts[k] = g_strdup(pos);
                }
            }
        }
        g_strfreev(ls);
    }
    g_free(out);
}

static gchar *part_describe(const char *dev) {
    gchar *fs, *label;
    guint64 bytes;
    part_probe(dev, &fs, &label, &bytes);
    gchar *sz = g_format_size(bytes);
    gchar *res;
    if (fs && label)  res = g_strdup_printf("%s — %s, %s, '%s'", dev, sz, fs, label);
    else if (fs)      res = g_strdup_printf("%s — %s, %s", dev, sz, fs);
    else              res = g_strdup_printf("%s — %s, (no filesystem)", dev, sz);
    g_free(sz); g_free(fs); g_free(label);
    return res;
}

static void populate_partitions(GtkComboBoxText *combo, gboolean include_none) {
    gtk_combo_box_text_remove_all(combo);
    if (include_none) gtk_combo_box_text_append(combo, "NONE", "(Do not use)");
    else gtk_combo_box_text_append(combo, "UNSET", "(select a partition)");

    FILE *fp = fopen("/proc/partitions", "r");
    if (!fp) { gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0); return; }
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        unsigned int major, minor;
        unsigned long long blocks;
        char name[64];
        if (sscanf(line, " %u %u %llu %63s", &major, &minor, &blocks, name) != 4) continue;
        if (strncmp(name, "loop", 4) == 0 || strncmp(name, "ram", 3) == 0 || strncmp(name, "sr", 2) == 0) continue;
        /* Only real partitions, not whole disks. */
        char sys_path[256];
        snprintf(sys_path, sizeof(sys_path), "/sys/class/block/%s/partition", name);
        if (!g_file_test(sys_path, G_FILE_TEST_EXISTS)) continue;
        char dev[80];
        snprintf(dev, sizeof(dev), "/dev/%s", name);
        if (dev_in_use_by_system(dev)) continue;   /* never offer the running system's partitions */
        gchar *lbl = part_describe(dev);
        gtk_combo_box_text_append(combo, dev, lbl);
        g_free(lbl);
    }
    fclose(fp);
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), 0);
}

/* ---- input validation ------------------------------------------------ */

static gboolean valid_hostname(const char *h) {
    size_t n = strlen(h);
    if (n == 0 || n > 63) return FALSE;
    if (h[0] == '-' || h[n - 1] == '-') return FALSE;
    for (; *h; h++)
        if (!g_ascii_isalnum(*h) && *h != '-') return FALSE;
    return TRUE;
}

static gboolean valid_username(const char *u) {
    static const char *const reserved[] = {
        "root", "nobody", "messagebus", "wheel", "sudo", "audio", "video", "input", "netdev", NULL
    };
    size_t n = strlen(u);
    if (n == 0 || n > 32) return FALSE;
    if (!(g_ascii_islower(u[0]) || u[0] == '_')) return FALSE;
    for (const char *c = u; *c; c++)
        if (!(g_ascii_islower(*c) || g_ascii_isdigit(*c) || *c == '_' || *c == '-')) return FALSE;
    for (int i = 0; reserved[i]; i++)
        if (strcmp(u, reserved[i]) == 0) return FALSE;
    return TRUE;
}

/* ====================================================================== */
/* Pages                                                                  */
/* ====================================================================== */

static GtkWidget *page_container(void) {
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20);
    return box;
}

static GtkWidget *labeled_row(GtkWidget *parent, const char *label_text) {
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *lbl = gtk_label_new(label_text);
    gtk_widget_set_size_request(lbl, 190, -1);
    gtk_label_set_xalign(GTK_LABEL(lbl), 0.0);
    gtk_box_pack_start(GTK_BOX(row), lbl, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(parent), row, FALSE, FALSE, 0);
    return row;
}

static GtkWidget *password_entry(void) {
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_visibility(GTK_ENTRY(e), FALSE);
    gtk_entry_set_input_purpose(GTK_ENTRY(e), GTK_INPUT_PURPOSE_PASSWORD);
    return e;
}

static GtkWidget *build_welcome_page(void) {
    GtkWidget *box = page_container();
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='xx-large' weight='bold'>RezzOS Installer</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 10);
    GtkWidget *desc = gtk_label_new(
        "This wizard will install RezzOS onto a disk.\n\n"
        "It will walk you through selecting a target disk, setting up an administrator "
        "and user account, and choosing a keyboard layout and console font.\n\n"
        "Click Next to begin.");
    gtk_label_set_line_wrap(GTK_LABEL(desc), TRUE);
    gtk_label_set_xalign(GTK_LABEL(desc), 0.0);
    gtk_box_pack_start(GTK_BOX(box), desc, FALSE, FALSE, 0);
    return box;
}

static void on_refresh_disks(GtkButton *b G_GNUC_UNUSED, gpointer d G_GNUC_UNUSED) {
    populate_disks();
    if (root_part_combo) populate_partitions(GTK_COMBO_BOX_TEXT(root_part_combo), FALSE);
    if (data_part_combo) populate_partitions(GTK_COMBO_BOX_TEXT(data_part_combo), TRUE);
}

static GtkWidget *build_disk_page(void) {
    GtkWidget *box = page_container();
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='large' weight='bold'>Select Target Disk</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);
    GtkWidget *warn = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(warn),
        "<span foreground='red' weight='bold'>In automatic mode all data on the selected disk will be erased.</span>");
    gtk_label_set_xalign(GTK_LABEL(warn), 0.0);
    gtk_label_set_line_wrap(GTK_LABEL(warn), TRUE);
    gtk_box_pack_start(GTK_BOX(box), warn, FALSE, FALSE, 0);
    GtkWidget *hint = gtk_label_new("Disks used by the running system are not listed.");
    gtk_label_set_xalign(GTK_LABEL(hint), 0.0);
    gtk_box_pack_start(GTK_BOX(box), hint, FALSE, FALSE, 0);
    disk_combo = gtk_combo_box_text_new();
    gtk_widget_set_margin_top(disk_combo, 6);
    gtk_box_pack_start(GTK_BOX(box), disk_combo, FALSE, FALSE, 6);
    GtkWidget *refresh = gtk_button_new_with_label("Refresh Disk List");
    g_signal_connect(refresh, "clicked", G_CALLBACK(on_refresh_disks), NULL);
    gtk_box_pack_start(GTK_BOX(box), refresh, FALSE, FALSE, 0);
    populate_disks();
    return box;
}

static void on_part_mode_changed(GtkComboBox *combo, gpointer data G_GNUC_UNUSED) {
    gboolean is_manual = (gtk_combo_box_get_active(combo) == 1);
    gtk_widget_set_sensitive(data_size_entry, !is_manual);
    gtk_widget_set_sensitive(root_part_combo, is_manual);
    gtk_widget_set_sensitive(data_part_combo, is_manual);
}

static GtkWidget *build_partition_page(void) {
    GtkWidget *box = page_container();
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='large' weight='bold'>Partition Layout</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);

    GtkWidget *r_mode = labeled_row(box, "Install mode");
    part_mode_combo = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(part_mode_combo), "Erase entire disk (automatic)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(part_mode_combo), "Manual partitions (dual-boot)");
    gtk_combo_box_set_active(GTK_COMBO_BOX(part_mode_combo), 0);
    gtk_box_pack_start(GTK_BOX(r_mode), part_mode_combo, TRUE, TRUE, 0);

    GtkWidget *r_auto = labeled_row(box, "Data partition size");
    data_size_entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(data_size_entry), "e.g. 20G (empty = half of the disk)");
    gtk_box_pack_start(GTK_BOX(r_auto), data_size_entry, TRUE, TRUE, 0);

    GtkWidget *r_manual_root = labeled_row(box, "Partition for RezzOS (/)");
    root_part_combo = gtk_combo_box_text_new();
    populate_partitions(GTK_COMBO_BOX_TEXT(root_part_combo), FALSE);
    gtk_box_pack_start(GTK_BOX(r_manual_root), root_part_combo, TRUE, TRUE, 0);

    GtkWidget *r_manual_data = labeled_row(box, "Data partition (/mnt/disk)");
    data_part_combo = gtk_combo_box_text_new();
    populate_partitions(GTK_COMBO_BOX_TEXT(data_part_combo), TRUE);
    gtk_box_pack_start(GTK_BOX(r_manual_data), data_part_combo, TRUE, TRUE, 0);

    GtkWidget *note = gtk_label_new(
        "Manual mode: the selected partitions will be formatted. On UEFI systems an existing "
        "EFI System Partition on the same disk is used and backed up; other systems are not touched.");
    gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
    gtk_label_set_xalign(GTK_LABEL(note), 0.0);
    gtk_box_pack_start(GTK_BOX(box), note, FALSE, FALSE, 4);

    g_signal_connect(part_mode_combo, "changed", G_CALLBACK(on_part_mode_changed), NULL);
    on_part_mode_changed(GTK_COMBO_BOX(part_mode_combo), NULL);
    return box;
}

static GtkWidget *build_users_page(void) {
    GtkWidget *box = page_container();
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='large' weight='bold'>System &amp; User Setup</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);

    GtkWidget *r0 = labeled_row(box, "Hostname");
    hostname_entry = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(hostname_entry), 63);
    gtk_entry_set_text(GTK_ENTRY(hostname_entry), "rezzos");
    gtk_box_pack_start(GTK_BOX(r0), hostname_entry, TRUE, TRUE, 0);

    GtkWidget *r1 = labeled_row(box, "Root password");
    root_pw1 = password_entry();
    gtk_box_pack_start(GTK_BOX(r1), root_pw1, TRUE, TRUE, 0);

    GtkWidget *r2 = labeled_row(box, "Confirm root password");
    root_pw2 = password_entry();
    gtk_box_pack_start(GTK_BOX(r2), root_pw2, TRUE, TRUE, 0);

    gtk_box_pack_start(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 4);

    GtkWidget *r3 = labeled_row(box, "Username");
    username_entry = gtk_entry_new();
    gtk_entry_set_max_length(GTK_ENTRY(username_entry), 32);
    gtk_entry_set_text(GTK_ENTRY(username_entry), "user");
    gtk_box_pack_start(GTK_BOX(r3), username_entry, TRUE, TRUE, 0);

    GtkWidget *r4 = labeled_row(box, "User password");
    user_pw1 = password_entry();
    gtk_box_pack_start(GTK_BOX(r4), user_pw1, TRUE, TRUE, 0);

    GtkWidget *r5 = labeled_row(box, "Confirm user password");
    user_pw2 = password_entry();
    gtk_box_pack_start(GTK_BOX(r5), user_pw2, TRUE, TRUE, 0);
    return box;
}

static GtkWidget *build_locale_page(void) {
    GtkWidget *box = page_container();
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='large' weight='bold'>Keyboard &amp; Font</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);

    GtkWidget *r1 = labeled_row(box, "Keyboard layout");
    keyboard_combo = gtk_combo_box_text_new();
    for (int i = 0; i < N_KB; i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(keyboard_combo), kb_options[i].label);
    gtk_combo_box_set_active(GTK_COMBO_BOX(keyboard_combo), 1);
    gtk_box_pack_start(GTK_BOX(r1), keyboard_combo, TRUE, TRUE, 0);

    GtkWidget *r2 = labeled_row(box, "Console font");
    font_combo = gtk_combo_box_text_new();
    for (int i = 0; i < N_FONT; i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(font_combo), font_options[i].label);
    gtk_combo_box_set_active(GTK_COMBO_BOX(font_combo), 0);
    gtk_box_pack_start(GTK_BOX(r2), font_combo, TRUE, TRUE, 0);
    return box;
}

static void on_confirm_toggled(GtkToggleButton *btn, gpointer data) {
    gtk_widget_set_sensitive(GTK_WIDGET(data), gtk_toggle_button_get_active(btn));
}

static GtkWidget *build_summary_page(void) {
    GtkWidget *box = page_container();
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='large' weight='bold'>Ready to Install</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);
    summary_label = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(summary_label), 0.0);
    gtk_label_set_line_wrap(GTK_LABEL(summary_label), TRUE);
    gtk_label_set_selectable(GTK_LABEL(summary_label), TRUE);
    gtk_box_pack_start(GTK_BOX(box), summary_label, FALSE, FALSE, 0);
    GtkWidget *warn = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(warn),
        "<span foreground='red' weight='bold'>WARNING: ALL DATA on the selected partitions will be erased!</span>");
    gtk_label_set_xalign(GTK_LABEL(warn), 0.0);
    gtk_label_set_line_wrap(GTK_LABEL(warn), TRUE);
    gtk_box_pack_start(GTK_BOX(box), warn, FALSE, FALSE, 10);
    confirm_check = gtk_check_button_new_with_label("I understand this will erase the selected partitions");
    g_signal_connect(confirm_check, "toggled", G_CALLBACK(on_confirm_toggled), install_btn);
    gtk_box_pack_start(GTK_BOX(box), confirm_check, FALSE, FALSE, 0);
    return box;
}

static GtkWidget *build_progress_page(void) {
    GtkWidget *box = page_container();
    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='large' weight='bold'>Installing RezzOS…</span>");
    gtk_label_set_xalign(GTK_LABEL(title), 0.0);
    gtk_box_pack_start(GTK_BOX(box), title, FALSE, FALSE, 6);
    progress_bar = gtk_progress_bar_new();
    gtk_box_pack_start(GTK_BOX(box), progress_bar, FALSE, FALSE, 0);
    status_label = gtk_label_new("Waiting for backend…");
    gtk_label_set_xalign(GTK_LABEL(status_label), 0.0);
    gtk_box_pack_start(GTK_BOX(box), status_label, FALSE, FALSE, 0);
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_vexpand(scroll, TRUE);
    progress_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(progress_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(progress_view), FALSE);
#if GTK_CHECK_VERSION(3, 16, 0)
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(progress_view), TRUE);
#endif
    progress_buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(progress_view));
    gtk_container_add(GTK_CONTAINER(scroll), progress_view);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    GtkWidget *btnrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    reboot_btn = gtk_button_new_with_label("Reboot Now");
    close_btn  = gtk_button_new_with_label("Close Installer");
    gtk_widget_set_sensitive(reboot_btn, FALSE);
    gtk_widget_set_sensitive(close_btn,  FALSE);
    gtk_box_pack_start(GTK_BOX(btnrow), reboot_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(btnrow), close_btn,  FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), btnrow, FALSE, FALSE, 6);
    return box;
}

/* ====================================================================== */
/* Backend process handling                                               */
/* ====================================================================== */

typedef struct { GString *buf; } StreamCtx;

/* Emit complete lines. Output is sanitised to valid UTF-8: raw bytes from
 * mkfs/grub/etc. could otherwise trigger GTK warnings or truncated text. */
static void stream_emit(StreamCtx *ctx, gboolean final) {
    for (;;) {
        char *nl = memchr(ctx->buf->str, '\n', ctx->buf->len);
        if (!nl) break;
        gsize len = (gsize)(nl - ctx->buf->str) + 1;
        gchar *chunk = g_utf8_make_valid(ctx->buf->str, (gssize)len);
        log_append(chunk);
        g_free(chunk);
        g_string_erase(ctx->buf, 0, (gssize)len);
    }
    if (final && ctx->buf->len > 0) {
        gchar *chunk = g_utf8_make_valid(ctx->buf->str, (gssize)ctx->buf->len);
        log_append(chunk);
        log_append("\n");
        g_free(chunk);
        g_string_truncate(ctx->buf, 0);
    }
}

static void finish_installation(gboolean ok) {
    if (install_done) return;
    install_done = TRUE;
    install_ok   = ok;
    if (pulse_timer) { g_source_remove(pulse_timer); pulse_timer = 0; }
    if (ok) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(progress_bar), 1.0);
        gtk_label_set_text(GTK_LABEL(status_label), "Installation finished successfully.");
        log_append("\n=== Installation finished successfully ===\n");
        gtk_widget_set_sensitive(reboot_btn, TRUE);
    } else {
        gtk_label_set_text(GTK_LABEL(status_label), "Installation FAILED — see the log above.");
        log_append("\n=== Installation FAILED — see the log above ===\n");
    }
    gtk_widget_set_sensitive(close_btn, TRUE);
}

/* Finish only after the child has exited AND all its output has been read,
 * otherwise the last (and most important) error lines could be lost. */
static void maybe_finish(void) {
    if (child_exited && open_streams == 0) finish_installation(child_ok);
}

static void stream_destroy(gpointer data) {
    StreamCtx *ctx = data;
    stream_emit(ctx, TRUE);
    g_string_free(ctx->buf, TRUE);
    g_free(ctx);
    open_streams--;
    maybe_finish();
}

static gboolean on_backend_output(GIOChannel *ch, GIOCondition cond G_GNUC_UNUSED, gpointer data) {
    StreamCtx *ctx = data;
    gchar tmp[4096];
    for (;;) {
        gsize n = 0;
        GIOStatus st = g_io_channel_read_chars(ch, tmp, sizeof(tmp), &n, NULL);
        if (n > 0) {
            g_string_append_len(ctx->buf, tmp, (gssize)n);
            stream_emit(ctx, FALSE);
        }
        if (st == G_IO_STATUS_NORMAL) continue;       /* drain everything, also after HUP */
        if (st == G_IO_STATUS_AGAIN)  return G_SOURCE_CONTINUE;
        return G_SOURCE_REMOVE;                       /* EOF or error */
    }
}

static gboolean pulse_cb(gpointer data G_GNUC_UNUSED) {
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(progress_bar));
    return G_SOURCE_CONTINUE;
}

static gboolean force_finish_cb(gpointer data G_GNUC_UNUSED) {
    /* A stray grandchild kept a pipe open: do not hang forever. */
    if (!install_done) finish_installation(child_ok);
    return G_SOURCE_REMOVE;
}

static gboolean force_kill_cb(gpointer data G_GNUC_UNUSED) {
    if (backend_pid > 0) kill(-backend_pid, SIGKILL);
    return G_SOURCE_REMOVE;
}

static void on_backend_exit(GPid pid, gint status, gpointer data G_GNUC_UNUSED) {
    child_ok = g_spawn_check_exit_status(status, NULL);
    child_exited = TRUE;
    g_spawn_close_pid(pid);
    backend_pid = 0;
    if (quit_after_exit) { gtk_main_quit(); return; }
    maybe_finish();
    if (!install_done) g_timeout_add_seconds(3, force_finish_cb, NULL);
}

/* Run the backend in its own session/process group so that an abort can
 * terminate the shell AND its children (cp, mkfs, grub-install...). */
static void backend_child_setup(gpointer data G_GNUC_UNUSED) {
    setsid();
}

static void start_installation(void) {
    int part_mode = gtk_combo_box_get_active(GTK_COMBO_BOX(part_mode_combo));
    const gchar *disk        = gtk_combo_box_get_active_id(GTK_COMBO_BOX(disk_combo));
    const gchar *manual_root = gtk_combo_box_get_active_id(GTK_COMBO_BOX(root_part_combo));
    const gchar *manual_data = gtk_combo_box_get_active_id(GTK_COMBO_BOX(data_part_combo));
    const gchar *data_size   = gtk_entry_get_text(GTK_ENTRY(data_size_entry));
    const gchar *hostname    = gtk_entry_get_text(GTK_ENTRY(hostname_entry));
    const gchar *root_pass   = gtk_entry_get_text(GTK_ENTRY(root_pw1));
    const gchar *username    = gtk_entry_get_text(GTK_ENTRY(username_entry));
    const gchar *user_pass   = gtk_entry_get_text(GTK_ENTRY(user_pw1));
    int kb_idx   = clamp_idx(gtk_combo_box_get_active(GTK_COMBO_BOX(keyboard_combo)), N_KB);
    int font_idx = clamp_idx(gtk_combo_box_get_active(GTK_COMBO_BOX(font_combo)), N_FONT);

    install_started = TRUE;

    guint64 data_sectors = 0;
    GError *err = NULL;
    if (part_mode == 0 && !parse_size_to_sectors(data_size, &data_sectors, &err)) {
        log_fmt("Cannot parse data partition size: %s\n", err->message);
        g_error_free(err);
        finish_installation(FALSE);
        return;
    }

    /* Minimal, explicit environment (do not inherit LD_PRELOAD, IFS, ENV, ...).
     * Passwords are NOT put in the environment: they go through stdin. */
    gchar **envp = NULL;
    envp = g_environ_setenv(envp, "PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", TRUE);
    envp = g_environ_setenv(envp, "LC_ALL", "C", TRUE);
    envp = g_environ_setenv(envp, "INSTALL_MODE", part_mode == 0 ? "auto" : "manual", TRUE);
    envp = g_environ_setenv(envp, "CHOSEN_DISK",  (part_mode == 0 && disk) ? disk : "", TRUE);
    envp = g_environ_setenv(envp, "MANUAL_ROOT",  (part_mode == 1 && manual_root) ? manual_root : "", TRUE);
    envp = g_environ_setenv(envp, "MANUAL_DATA",  (part_mode == 1 && manual_data) ? manual_data : "NONE", TRUE);
    envp = g_environ_setenv(envp, "CFG_HOSTNAME", hostname, TRUE);
    envp = g_environ_setenv(envp, "CFG_USERNAME", username, TRUE);
    envp = g_environ_setenv(envp, "CFG_KEYMAP",     kb_options[kb_idx].keymap, TRUE);
    envp = g_environ_setenv(envp, "CFG_KEYMAP_OPT", kb_options[kb_idx].opt,    TRUE);
    envp = g_environ_setenv(envp, "CFG_FONT",       font_options[font_idx].value, TRUE);
    {
        gchar *sectors_str = g_strdup_printf("%" G_GUINT64_FORMAT, data_sectors);
        envp = g_environ_setenv(envp, "DATA_SECTORS", sectors_str, TRUE);
        g_free(sectors_str);
    }

    /* Run through /bin/sh explicitly: /run may be mounted noexec. */
    gchar *argv[] = { (gchar *)"/bin/sh", (gchar *)backend_path, NULL };
    GPid pid;
    gint stdin_fd = -1, stdout_fd = -1, stderr_fd = -1;
    gboolean ok = g_spawn_async_with_pipes(NULL, argv, envp,
                                           G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_CLOEXEC_PIPES,
                                           backend_child_setup, NULL, &pid,
                                           &stdin_fd, &stdout_fd, &stderr_fd, &err);
    g_strfreev(envp);

    if (!ok) {
        log_fmt("Failed to start backend: %s\n", err->message);
        g_error_free(err);
        finish_installation(FALSE);
        return;
    }
    backend_pid = pid;

    /* Hand over the passwords through stdin, then wipe our copy. */
    {
        gchar *secrets = g_strdup_printf("%s\n%s\n", root_pass, user_pass);
        size_t len = strlen(secrets), off = 0;
        while (off < len) {
            ssize_t w = write(stdin_fd, secrets + off, len - off);
            if (w < 0) { if (errno == EINTR) continue; break; }
            off += (size_t)w;
        }
        close(stdin_fd);
        secure_zero(secrets, len);
        g_free(secrets);
    }

    gint fds[2] = { stdout_fd, stderr_fd };
    open_streams = 2;
    for (int i = 0; i < 2; i++) {
        GIOChannel *ch = g_io_channel_unix_new(fds[i]);
        g_io_channel_set_encoding(ch, NULL, NULL);
        g_io_channel_set_flags(ch, G_IO_FLAG_NONBLOCK, NULL);
        g_io_channel_set_close_on_unref(ch, TRUE);
        StreamCtx *ctx = g_new0(StreamCtx, 1);
        ctx->buf = g_string_new(NULL);
        g_io_add_watch_full(ch, G_PRIORITY_DEFAULT, G_IO_IN | G_IO_HUP | G_IO_ERR,
                            on_backend_output, ctx, stream_destroy);
        g_io_channel_unref(ch);   /* the watch keeps its own reference */
    }
    g_child_watch_add(pid, on_backend_exit, NULL);

    gtk_progress_bar_set_pulse_step(GTK_PROGRESS_BAR(progress_bar), 0.05);
    pulse_timer = g_timeout_add(120, pulse_cb, NULL);
    gtk_label_set_text(GTK_LABEL(status_label), "Installation in progress…");
}

/* ====================================================================== */
/* Summary / validation / navigation                                      */
/* ====================================================================== */

static void refresh_summary(void) {
    int mode = gtk_combo_box_get_active(GTK_COMBO_BOX(part_mode_combo));
    const gchar *disk        = gtk_combo_box_get_active_id(GTK_COMBO_BOX(disk_combo));
    const gchar *manual_root = gtk_combo_box_get_active_id(GTK_COMBO_BOX(root_part_combo));
    const gchar *manual_data = gtk_combo_box_get_active_id(GTK_COMBO_BOX(data_part_combo));
    const gchar *data_size   = gtk_entry_get_text(GTK_ENTRY(data_size_entry));
    const gchar *hostname    = gtk_entry_get_text(GTK_ENTRY(hostname_entry));
    const gchar *username    = gtk_entry_get_text(GTK_ENTRY(username_entry));
    int kb_idx   = clamp_idx(gtk_combo_box_get_active(GTK_COMBO_BOX(keyboard_combo)), N_KB);
    int font_idx = clamp_idx(gtk_combo_box_get_active(GTK_COMBO_BOX(font_combo)), N_FONT);

    GString *gs = g_string_new(NULL);
    if (mode == 0) {
        gchar *d = g_markup_escape_text(disk ? disk : "(none)", -1);
        gchar *s = g_markup_escape_text((data_size && *data_size) ? data_size : "half of the disk (default)", -1);
        g_string_append_printf(gs, "<b>Mode:</b> Erase entire disk %s (automatic partitioning)\n"
                                   "<b>Data partition:</b> %s\n", d, s);
        g_free(d); g_free(s);
    } else {
        g_string_append(gs, "<b>Mode:</b> Manual partitions (dual-boot)\n");
    }
    gchar *h = g_markup_escape_text(hostname, -1);
    gchar *u = g_markup_escape_text(username, -1);
    gchar *k = g_markup_escape_text(kb_options[kb_idx].label, -1);
    gchar *f = g_markup_escape_text(font_options[font_idx].label, -1);
    g_string_append_printf(gs, "<b>Hostname:</b> %s\n<b>User account:</b> %s\n"
                               "<b>Keyboard:</b> %s\n<b>Console font:</b> %s", h, u, k, f);
    g_free(h); g_free(u); g_free(k); g_free(f);

    if (mode == 1) {
        gchar *rd = manual_root ? part_describe(manual_root) : g_strdup("-");
        gchar *rde = g_markup_escape_text(rd, -1);
        g_string_append_printf(gs, "\n\n<b>Will be FORMATTED:</b>\n  /  →  %s", rde);
        g_free(rd); g_free(rde);
        if (manual_data && g_strcmp0(manual_data, "NONE") != 0) {
            gchar *dd = part_describe(manual_data);
            gchar *dde = g_markup_escape_text(dd, -1);
            g_string_append_printf(gs, "\n  /mnt/disk  →  %s", dde);
            g_free(dd); g_free(dde);
        }
        g_string_append(gs, "\n\n<b>Not touched:</b> all other partitions and the boot loaders of other systems "
                            "(a copy of the EFI partition is kept in /root/esp-backup).");
    }
    gtk_label_set_markup(GTK_LABEL(summary_label), gs->str);
    g_string_free(gs, TRUE);
}

static gboolean validate_page(int page) {
    if (page == PAGE_DISK) {
        if (!gtk_combo_box_get_active_id(GTK_COMBO_BOX(disk_combo))) {
            show_message(GTK_MESSAGE_ERROR, "No disk selected.");
            return FALSE;
        }
        return TRUE;
    }
    if (page == PAGE_PARTITION) {
        int mode = gtk_combo_box_get_active(GTK_COMBO_BOX(part_mode_combo));
        if (mode == 0) {
            const gchar *s = gtk_entry_get_text(GTK_ENTRY(data_size_entry));
            guint64 data = 0;
            GError *err = NULL;
            if (!parse_size_to_sectors(s, &data, &err)) {
                show_message(GTK_MESSAGE_ERROR, "Invalid data partition size: %s", err->message);
                g_error_free(err);
                return FALSE;
            }
            /* Check that the root partition will be large enough (same math as the backend). */
            const gchar *disk = gtk_combo_box_get_active_id(GTK_COMBO_BOX(disk_combo));
            if (disk) {
                guint64 total = disk_sectors(strrchr(disk, '/') ? strrchr(disk, '/') + 1 : disk);
                guint64 used = ALIGN_SECTORS + (g_file_test("/sys/firmware/efi", G_FILE_TEST_IS_DIR) ? ESP_SECTORS_UEFI : 0);
                guint64 avail = total > used ? total - used : 0;
                if (data == 0) data = avail / 2;
                if (avail == 0 || data + SAFETY_SECTORS >= avail ||
                    avail - data - SAFETY_SECTORS < MIN_ROOT_SECTORS) {
                    show_message(GTK_MESSAGE_ERROR,
                                 "The disk is too small for this layout: the root partition needs at least 2 GB. "
                                 "Use a smaller data partition or a larger disk.");
                    return FALSE;
                }
            }
        } else {
            const gchar *r = gtk_combo_box_get_active_id(GTK_COMBO_BOX(root_part_combo));
            if (!r || !g_str_has_prefix(r, "/dev/")) {
                show_message(GTK_MESSAGE_ERROR, "Select a partition for RezzOS.");
                return FALSE;
            }
            const gchar *dd = gtk_combo_box_get_active_id(GTK_COMBO_BOX(data_part_combo));
            if (dd && g_strcmp0(dd, "NONE") != 0 && g_strcmp0(dd, r) == 0) {
                show_message(GTK_MESSAGE_ERROR, "The data partition cannot be the same as the root partition.");
                return FALSE;
            }
        }
        return TRUE;
    }
    if (page == PAGE_USERS) {
        const gchar *hn  = gtk_entry_get_text(GTK_ENTRY(hostname_entry));
        const gchar *rp1 = gtk_entry_get_text(GTK_ENTRY(root_pw1));
        const gchar *rp2 = gtk_entry_get_text(GTK_ENTRY(root_pw2));
        const gchar *un  = gtk_entry_get_text(GTK_ENTRY(username_entry));
        const gchar *up1 = gtk_entry_get_text(GTK_ENTRY(user_pw1));
        const gchar *up2 = gtk_entry_get_text(GTK_ENTRY(user_pw2));
        const gchar *msg = NULL;
        if (!valid_hostname(hn))
            msg = "Invalid hostname. Use 1-63 letters, digits or hyphens (no leading or trailing hyphen).";
        else if (!*rp1 || strcmp(rp1, rp2) != 0)
            msg = "Root passwords are empty or do not match.";
        else if (!valid_username(un))
            msg = "Invalid username. Use lowercase letters, digits, '_' or '-', starting with a letter or '_' "
                  "(max 32 characters). System names such as root, wheel or audio are reserved.";
        else if (!*up1 || strcmp(up1, up2) != 0)
            msg = "User passwords are empty or do not match.";
        if (msg) { show_message(GTK_MESSAGE_ERROR, "%s", msg); return FALSE; }
        return TRUE;
    }
    return TRUE;
}

static void show_page(int page) {
    current_page = page;
    gtk_stack_set_visible_child_name(GTK_STACK(stack), page_names[page]);
    gtk_widget_set_visible(back_btn,    page > PAGE_WELCOME && page < PAGE_PROGRESS);
    gtk_widget_set_visible(next_btn,    page < PAGE_SUMMARY);
    gtk_widget_set_visible(install_btn, page == PAGE_SUMMARY);
    if (page == PAGE_SUMMARY) {
        refresh_summary();
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(confirm_check), FALSE);
        gtk_widget_set_sensitive(install_btn, FALSE);
    }
}

static void on_back_clicked(GtkButton *b G_GNUC_UNUSED, gpointer d G_GNUC_UNUSED) {
    if (current_page > PAGE_WELCOME && !install_started) show_page(current_page - 1);
}

static void on_next_clicked(GtkButton *b G_GNUC_UNUSED, gpointer d G_GNUC_UNUSED) {
    if (current_page >= PAGE_SUMMARY) return;
    if (!validate_page(current_page)) return;
    show_page(current_page + 1);
}

static gboolean confirm_manual_format(void) {
    if (gtk_combo_box_get_active(GTK_COMBO_BOX(part_mode_combo)) != 1) return TRUE;
    const gchar *root = gtk_combo_box_get_active_id(GTK_COMBO_BOX(root_part_combo));
    const gchar *data = gtk_combo_box_get_active_id(GTK_COMBO_BOX(data_part_combo));
    gchar *rd = root ? part_describe(root) : g_strdup("?");
    gchar *dd = (data && g_strcmp0(data, "NONE") != 0) ? part_describe(data) : NULL;
    GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_YES_NO,
        "These partitions will be FORMATTED and all data on them will be lost:\n\n  /  :  %s%s%s\n\n"
        "Make sure this is not a partition of another system (for example NixOS) and not the EFI partition.\n"
        "Continue?",
        rd, dd ? "\n  /mnt/disk  :  " : "", dd ? dd : "");
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_NO);
    gint r = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    g_free(rd); g_free(dd);
    return r == GTK_RESPONSE_YES;
}

static void on_install_clicked(GtkButton *b G_GNUC_UNUSED, gpointer d G_GNUC_UNUSED) {
    if (install_started) return;
    if (!confirm_manual_format()) return;
    /* Disable the button immediately: no double start. */
    gtk_widget_set_sensitive(install_btn, FALSE);
    show_page(PAGE_PROGRESS);
    start_installation();
}

static void on_reboot_clicked(GtkButton *b G_GNUC_UNUSED, gpointer d G_GNUC_UNUSED) {
    if (!install_done || !install_ok) return;
    GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
                                            GTK_BUTTONS_YES_NO, "Reboot now?");
    gint r = gtk_dialog_run(GTK_DIALOG(dlg));
    gtk_widget_destroy(dlg);
    if (r != GTK_RESPONSE_YES) return;
    sync();
    gboolean started;
    if (g_file_test("/run/systemd/system", G_FILE_TEST_IS_DIR))
        started = g_spawn_command_line_async("systemctl reboot", NULL);
    else
        started = g_spawn_command_line_async("reboot", NULL) ||
                  g_spawn_command_line_async("/sbin/reboot", NULL);
    if (!started)
        show_message(GTK_MESSAGE_ERROR, "Could not run the reboot command. Please reboot manually.");
}

static void on_close_clicked(GtkButton *b G_GNUC_UNUSED, gpointer d G_GNUC_UNUSED) {
    gtk_main_quit();
}

static gboolean on_delete_event(GtkWidget *w G_GNUC_UNUSED, GdkEvent *e G_GNUC_UNUSED, gpointer d G_GNUC_UNUSED) {
    if (install_started && !install_done && backend_pid > 0) {
        GtkWidget *dlg = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
            GTK_MESSAGE_WARNING, GTK_BUTTONS_YES_NO,
            "Installation is in progress. Aborting now may leave the target disk unbootable. Abort anyway?");
        gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_NO);
        gint r = gtk_dialog_run(GTK_DIALOG(dlg));
        gtk_widget_destroy(dlg);
        if (r != GTK_RESPONSE_YES) return TRUE;
        /* Stop the whole process group, then wait for the backend's cleanup
         * (unmounts) to finish before quitting. SIGKILL as a last resort. */
        quit_after_exit = TRUE;
        gtk_widget_set_sensitive(window, FALSE);
        kill(-backend_pid, SIGTERM);
        g_timeout_add_seconds(20, force_kill_cb, NULL);
        return TRUE;
    }
    gtk_main_quit();
    return FALSE;
}

int main(int argc, char *argv[]) {
    signal(SIGPIPE, SIG_IGN);
    gtk_init(&argc, &argv);
    if (getuid() != 0) {
        GtkWidget *dlg = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
                                                "rezzinstall must be run as root.");
        gtk_dialog_run(GTK_DIALOG(dlg)); gtk_widget_destroy(dlg); return 1;
    }
    GError *err = NULL;
    if (!write_backend_script(&err)) {
        GtkWidget *dlg = gtk_message_dialog_new(NULL, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
                                                "Cannot deploy backend: %s", err->message);
        gtk_dialog_run(GTK_DIALOG(dlg)); gtk_widget_destroy(dlg); g_error_free(err); return 1;
    }
    atexit(remove_backend_script);

    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "RezzOS Installer");
    gtk_window_set_default_size(GTK_WINDOW(window), 680, 600);
    gtk_window_set_position(GTK_WINDOW(window), GTK_WIN_POS_CENTER);
    g_signal_connect(window, "delete-event", G_CALLBACK(on_delete_event), NULL);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(window), vbox);

    stack = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_box_pack_start(GTK_BOX(vbox), stack, TRUE, TRUE, 0);

    /* The buttons must exist before the summary page is built (it references install_btn). */
    GtkWidget *btnbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(btnbar), 10);
    back_btn    = gtk_button_new_with_label("Back");
    next_btn    = gtk_button_new_with_label("Next");
    install_btn = gtk_button_new_with_label("Install");
    g_signal_connect(back_btn,    "clicked", G_CALLBACK(on_back_clicked),    NULL);
    g_signal_connect(next_btn,    "clicked", G_CALLBACK(on_next_clicked),    NULL);
    g_signal_connect(install_btn, "clicked", G_CALLBACK(on_install_clicked), NULL);
    gtk_box_pack_end(GTK_BOX(btnbar), next_btn,    FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(btnbar), install_btn, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(btnbar), back_btn,    FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), btnbar, FALSE, FALSE, 0);

    gtk_stack_add_named(GTK_STACK(stack), build_welcome_page(),   page_names[PAGE_WELCOME]);
    gtk_stack_add_named(GTK_STACK(stack), build_disk_page(),      page_names[PAGE_DISK]);
    gtk_stack_add_named(GTK_STACK(stack), build_partition_page(), page_names[PAGE_PARTITION]);
    gtk_stack_add_named(GTK_STACK(stack), build_users_page(),     page_names[PAGE_USERS]);
    gtk_stack_add_named(GTK_STACK(stack), build_locale_page(),    page_names[PAGE_LOCALE]);
    gtk_stack_add_named(GTK_STACK(stack), build_summary_page(),   page_names[PAGE_SUMMARY]);
    gtk_stack_add_named(GTK_STACK(stack), build_progress_page(),  page_names[PAGE_PROGRESS]);

    g_signal_connect(reboot_btn, "clicked", G_CALLBACK(on_reboot_clicked), NULL);
    g_signal_connect(close_btn,  "clicked", G_CALLBACK(on_close_clicked),  NULL);

    gtk_widget_show_all(window);
    show_page(PAGE_WELCOME);
    gtk_main();
    return 0;
}
