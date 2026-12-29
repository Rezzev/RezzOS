/*
 * rezzinstall.c — single-file command-line installer wizard for RezzOS.
 *
 * Build:
 *   gcc -O2 -Wall -Wextra -o rezzinstall rezzinstall.c
 */

#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

/* ====================================================================== */
/* Embedded backend script                                                */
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
"# The front end sends SIGTERM to the whole process group when the user aborts.\n"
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
"# Prints a block device and every device it is built on (LUKS, LVM, md).\n"
"dev_tree() {\n"
"    echo \"$1\"\n"
"    for dt_s in /sys/class/block/\"$1\"/slaves/*; do\n"
"        if [ -e \"$dt_s\" ]; then dev_tree \"$(basename \"$dt_s\")\"; fi\n"
"    done\n"
"}\n"
"\n"
"# Names of the devices that hold the running system. Uses major:minor so that\n"
"# /dev/root, /dev/mapper/* and similar aliases are recognised too.\n"
"protected_devs() {\n"
"    awk '$5==\"/\" || $5==\"/boot\" || $5==\"/usr\" || $5==\"/var\" || $5==\"/home\" || $5==\"/mnt/disk\" {\n"
"             for (i = 7; i < NF; i++) if ($i == \"-\") { print $3, $(i+2); break } }' /proc/self/mountinfo |\n"
"    while read -r pm_id pm_src; do\n"
"        if [ -e \"/sys/dev/block/$pm_id\" ]; then\n"
"            dev_tree \"$(basename \"$(readlink -f \"/sys/dev/block/$pm_id\")\")\"\n"
"        fi\n"
"        if [ -b \"$pm_src\" ]; then dev_tree \"$(basename \"$(readlink -f \"$pm_src\")\")\"; fi\n"
"    done\n"
"}\n"
"\n"
"# Succeeds when the device holds the running system or the live data partition.\n"
"is_protected() {\n"
"    protected_devs | grep -qx \"$(basename \"$(readlink -f \"$1\")\")\"\n"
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
"for cmd in cp dd sync grub-install mkfs.ext4 blkid mount umount chroot awk sed tr readlink mktemp basename dirname grep od; do\n"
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
"        if [ \"$chk_t\" = \"$ESP_GUID\" ] || [ \"$chk_t\" = \"ef\" ] || [ \"$chk_t\" = \"0xef\" ]; then\n"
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
"# ---------------------------------------------------------------------\n"
"# Pre-flight checks: fail BEFORE anything is formatted or erased\n"
"# ---------------------------------------------------------------------\n"
"[ -s /boot/bzImage ] || die \"/boot/bzImage is missing on the installation system\"\n"
"[ -f /init ] || die \"/init is missing on the installation system\"\n"
"if [ \"$FW\" = \"uefi\" ]; then GRUB_PLATFORM=x86_64-efi; else GRUB_PLATFORM=i386-pc; fi\n"
"[ -d \"/usr/lib/grub/$GRUB_PLATFORM\" ] || die \"GRUB modules for $GRUB_PLATFORM are missing\"\n"
"ROOT_HASH=$(hash_password \"$CFG_ROOT_PASS\") || die \"cannot hash the root password (SHA-512 required)\"\n"
"USER_HASH=$(hash_password \"$CFG_USER_PASS\") || die \"cannot hash the user password (SHA-512 required)\"\n"
"CFG_ROOT_PASS=\n"
"CFG_USER_PASS=\n"
"\n"
"if [ \"$INSTALL_MODE\" = \"manual\" ] && [ \"$FW\" = \"uefi\" ]; then\n"
"    ESP_PART=\n"
"    for p in $(disk_parts \"$CHOSEN_DISK\"); do\n"
"        if [ \"$p\" = \"$MANUAL_ROOT\" ] || [ \"$p\" = \"$MANUAL_DATA\" ]; then continue; fi\n"
"        pt=$(part_type \"$p\")\n"
"        if [ \"$pt\" = \"$ESP_GUID\" ] || [ \"$pt\" = \"ef\" ] || [ \"$pt\" = \"0xef\" ]; then ESP_PART=$p; break; fi\n"
"    done\n"
"    if [ -z \"$ESP_PART\" ]; then\n"
"        for p in $(disk_parts \"$CHOSEN_DISK\"); do\n"
"            if [ \"$p\" = \"$MANUAL_ROOT\" ] || [ \"$p\" = \"$MANUAL_DATA\" ]; then continue; fi\n"
"            if [ \"$(blkid_tag TYPE \"$p\")\" = \"vfat\" ]; then ESP_PART=$p; break; fi\n"
"        done\n"
"    fi\n"
"    [ -n \"$ESP_PART\" ] || die \"no EFI System Partition on $CHOSEN_DISK: create a ~512 MB partition of type EFI System first\"\n"
"fi\n"
"if [ \"$INSTALL_MODE\" = \"manual\" ] && [ \"$FW\" = \"bios\" ] && command -v sfdisk >/dev/null 2>&1; then\n"
"    PT_DUMP=$(sfdisk -d \"$CHOSEN_DISK\" 2>/dev/null) || PT_DUMP=\n"
"    case \"$PT_DUMP\" in\n"
"        *\"label: gpt\"*)\n"
"            echo \"$PT_DUMP\" | grep -qi 'type=21686148-6449-6E6F-744E-656564454649' ||\n"
"                die \"GPT disk without a BIOS boot partition: create a 1 MB partition of type 'BIOS boot' first\" ;;\n"
"    esac\n"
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
"        cp -a \"$TARGET_MOUNT/boot/efi/.\" \"$TARGET_MOUNT/root/esp-backup/\" || die \"cannot back up the EFI partition\"\n"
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
/* Constants and state                                                    */
/* ====================================================================== */

#define BACKEND_TMP_PATH "/run/rezzinstall-backend.sh"
#define LOCK_PATH        "/run/rezzinstall.lock"
#define LOG_PATH         "/run/rezzinstall.log"

/* Disk and partition sizes; keep in sync with the backend. */
#define ESP_SECTORS_UEFI 524288ULL
#define ALIGN_SECTORS    2048ULL
#define SAFETY_SECTORS   2048ULL
#define MIN_ROOT_SECTORS (2ULL * 2097152ULL)

#define MAX_DEVS 128
#define DEV_LEN  80
#define INPUT_LEN 512

#define N_ELEM(a) ((int)(sizeof(a) / sizeof((a)[0])))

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

static struct {
    int  manual;
    char disk[DEV_LEN];
    char data_size[INPUT_LEN];
    char root_part[DEV_LEN];
    char data_part[DEV_LEN];        /* "NONE" = do not use */
    char hostname[INPUT_LEN];
    char username[INPUT_LEN];
    char root_pass[INPUT_LEN];
    char user_pass[INPUT_LEN];
    int  kb, font;
} cfg = {
    .data_part = "NONE", .hostname = "rezzos", .username = "user", .kb = 1, .font = 0
};

static volatile sig_atomic_t got_int = 0, got_term = 0;
static struct termios saved_tio;
static int have_tio = 0;
static int backend_written = 0;

/* ====================================================================== */
/* Terminal helpers                                                       */
/* ====================================================================== */

enum { NAV_NEXT, NAV_BACK, NAV_QUIT };

static void secure_zero(void *p, size_t n) {
    volatile unsigned char *v = p;
    while (n--) *v++ = 0;
}

static void cleanup(void) {
    if (have_tio) tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_tio);
    if (backend_written) unlink(BACKEND_TMP_PATH);
    secure_zero(cfg.root_pass, sizeof(cfg.root_pass));
    secure_zero(cfg.user_pass, sizeof(cfg.user_pass));
}

static void on_signal(int sig) {
    if (sig == SIGINT) got_int = 1;
    else got_term = 1;
}

static void heading(const char *title) {
    printf("\n=== %s ===\n\n", title);
}

/* Reads one line. Returns NAV_NEXT, NAV_BACK (":back") or NAV_QUIT
 * (":quit", end of input, Ctrl+C). The terminal stays in canonical mode. */
static int prompt_line(const char *prompt, char *out, size_t size, int secret) {
    size_t len = 0;
    int too_long = 0, eof = 0;

    if (secret && have_tio) {
        struct termios t = saved_tio;
        t.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &t);
    }
    printf("%s", prompt);
    fflush(stdout);
    while (!got_int && !got_term) {
        char c;
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { eof = 1; break; }
        if (c == '\n') break;
        if (len + 1 < size) out[len++] = c;
        else too_long = 1;
    }
    out[len] = '\0';
    if (secret && have_tio) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_tio);
        printf("\n");
    }
    if (eof || got_int || got_term) { printf("\n"); return NAV_QUIT; }
    if (too_long) {
        printf("Input is too long.\n");
        secure_zero(out, size);
        return prompt_line(prompt, out, size, secret);
    }
    if (strcmp(out, ":back") == 0) return NAV_BACK;
    if (strcmp(out, ":quit") == 0) return NAV_QUIT;
    return NAV_NEXT;
}

static void strip(char *s) {
    char *p = s;
    while (isspace((unsigned char)*p)) p++;
    size_t n = strlen(p);
    while (n && isspace((unsigned char)p[n - 1])) n--;
    memmove(s, p, n);
    s[n] = '\0';
}

/* Asks for a number in 1..count. Empty input keeps def (if def >= 0).
 * If refresh is not NULL, "r" sets *refresh. */
static int prompt_choice(int count, int def, int *choice, int *refresh) {
    for (;;) {
        char line[64], prompt[96];
        if (def >= 0) snprintf(prompt, sizeof(prompt), "Choice [%d]: ", def + 1);
        else snprintf(prompt, sizeof(prompt), "Choice: ");
        int nav = prompt_line(prompt, line, sizeof(line), 0);
        if (nav != NAV_NEXT) return nav;
        strip(line);
        if (refresh && (strcmp(line, "r") == 0 || strcmp(line, "R") == 0)) {
            *refresh = 1;
            return NAV_NEXT;
        }
        if (!*line && def >= 0) { *choice = def; return NAV_NEXT; }
        char *end;
        long v = strtol(line, &end, 10);
        if (*line && !*end && v >= 1 && v <= count) { *choice = (int)v - 1; return NAV_NEXT; }
        printf("Enter a number from 1 to %d.\n", count);
    }
}

/* ====================================================================== */
/* System probing                                                         */
/* ====================================================================== */

static int read_first_line(const char *path, char *out, size_t size) {
    FILE *f = fopen(path, "r");
    out[0] = '\0';
    if (!f) return 0;
    if (!fgets(out, (int)size, f)) out[0] = '\0';
    fclose(f);
    strip(out);
    return 1;
}

static unsigned long long sys_value(const char *name, const char *attr) {
    char path[512], s[64];
    snprintf(path, sizeof(path), "/sys/class/block/%s/%s", name, attr);
    return read_first_line(path, s, sizeof(s)) ? strtoull(s, NULL, 10) : 0;
}

static int is_partition(const char *name) {
    char path[512];
    snprintf(path, sizeof(path), "/sys/class/block/%s/partition", name);
    return access(path, F_OK) == 0;
}

static const char *base_name(const char *p) {
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

/* Sizes are shown in binary units, the same ones the size input uses. */
static void format_size(unsigned long long sectors, char *out, size_t size) {
    double mib = (double)sectors / 2048.0;
    if (mib >= 1024.0) snprintf(out, size, "%.1f GiB", mib / 1024.0);
    else snprintf(out, size, "%.0f MiB", mib);
}

/* ---- "is this device used by the running system?" -------------------- */

static char protected_names[MAX_DEVS][DEV_LEN];
static int n_protected = 0;

static void protect_tree(const char *name, int depth) {
    if (depth > 8 || n_protected >= MAX_DEVS) return;
    snprintf(protected_names[n_protected++], DEV_LEN, "%s", name);
    char path[512];
    snprintf(path, sizeof(path), "/sys/class/block/%s/slaves", name);
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
        if (e->d_name[0] != '.') protect_tree(e->d_name, depth + 1);
    closedir(d);
}

static void protect_link(const char *path) {
    char real[4096];
    if (realpath(path, real)) protect_tree(base_name(real), 0);
}

static void scan_protected(void) {
    static const char *const mps[] = { "/", "/boot", "/usr", "/var", "/home", "/mnt/disk" };
    n_protected = 0;
    FILE *f = fopen("/proc/self/mountinfo", "r");
    if (!f) return;
    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        unsigned int maj, min;
        char mp[1024], src[1024], path[64];
        if (sscanf(line, "%*u %*u %u:%u %*s %1023s", &maj, &min, mp) != 3) continue;
        int wanted = 0;
        for (int i = 0; i < N_ELEM(mps); i++)
            if (strcmp(mp, mps[i]) == 0) wanted = 1;
        if (!wanted) continue;
        snprintf(path, sizeof(path), "/sys/dev/block/%u:%u", maj, min);
        protect_link(path);
        const char *sep = strstr(line, " - ");
        struct stat st;
        if (sep && sscanf(sep + 3, "%*s %1023s", src) == 1 &&
            stat(src, &st) == 0 && S_ISBLK(st.st_mode))
            protect_link(src);
    }
    fclose(f);
}

static int is_protected(const char *name) {
    for (int i = 0; i < n_protected; i++)
        if (strcmp(protected_names[i], name) == 0) return 1;
    return 0;
}

static int disk_in_use(const char *name) {
    if (is_protected(name)) return 1;
    for (int i = 0; i < n_protected; i++)
        if (is_partition(protected_names[i])) {
            char path[512];
            snprintf(path, sizeof(path), "/sys/block/%s/%s", name, protected_names[i]);
            if (access(path, F_OK) == 0) return 1;
        }
    return 0;
}

/* Is the device (or, for a disk, any of its partitions) mounted right now? */
static int is_mounted(const char *dev) {
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return 0;
    char line[4096], src[1024];
    size_t n = strlen(dev);
    int res = 0;
    int whole = !is_partition(base_name(dev));
    while (!res && fgets(line, sizeof(line), f)) {
        if (sscanf(line, "%1023s", src) != 1 || strncmp(src, dev, n) != 0) continue;
        if (!src[n]) res = 1;
        else if (whole) {
            const char *s = src + n;
            if (isdigit((unsigned char)dev[n - 1])) { if (*s != 'p') continue; s++; }
            if (isdigit((unsigned char)*s)) res = 1;
        }
    }
    fclose(f);
    return res;
}

static int cmp_dev(const void *a, const void *b) {
    return strverscmp((const char *)a, (const char *)b);
}

static int list_disks(char devs[][DEV_LEN]) {
    static const char *const skip[] = { "loop", "ram", "zram", "sr", "fd", "nbd", "dm-" };
    int n = 0;
    scan_protected();
    DIR *d = opendir("/sys/block");
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < MAX_DEVS) {
        const char *name = e->d_name;
        if (name[0] == '.' || strlen(name) + 6 > DEV_LEN) continue;
        int skipped = 0;
        for (int i = 0; i < N_ELEM(skip); i++)
            if (strncmp(name, skip[i], strlen(skip[i])) == 0) skipped = 1;
        /* eMMC boot areas, empty card readers and read-only devices. */
        if (strncmp(name, "mmcblk", 6) == 0 && (strstr(name, "boot") || strstr(name, "rpmb"))) skipped = 1;
        if (skipped || sys_value(name, "size") == 0 || sys_value(name, "ro") != 0) continue;
        if (disk_in_use(name)) continue;   /* never offer the disk we are running from */
        char dev[512];
        snprintf(dev, sizeof(dev), "/dev/%s", name);
        if (access(dev, F_OK) != 0) continue;
        snprintf(devs[n++], DEV_LEN, "%.*s", DEV_LEN - 1, dev);
    }
    closedir(d);
    qsort(devs, (size_t)n, DEV_LEN, cmp_dev);
    return n;
}

static void disk_describe(const char *dev, char *out, size_t size) {
    char path[512], model[128], sz[32];
    const char *name = base_name(dev);
    snprintf(path, sizeof(path), "/sys/block/%s/device/model", name);
    read_first_line(path, model, sizeof(model));
    format_size(sys_value(name, "size"), sz, sizeof(sz));
    snprintf(out, size, "%s — %s (%s)%s", dev, sz, *model ? model : "Disk",
             is_mounted(dev) ? " [has mounted partitions]" : "");
}

static int list_partitions(char devs[][DEV_LEN]) {
    int n = 0;
    scan_protected();
    FILE *fp = fopen("/proc/partitions", "r");
    if (!fp) return 0;
    char line[256];
    while (fgets(line, sizeof(line), fp) && n < MAX_DEVS) {
        unsigned int major, minor;
        unsigned long long blocks;
        char name[64];
        if (sscanf(line, " %u %u %llu %63s", &major, &minor, &blocks, name) != 4) continue;
        if (strncmp(name, "loop", 4) == 0 || strncmp(name, "ram", 3) == 0 || strncmp(name, "sr", 2) == 0) continue;
        if (!is_partition(name)) continue;       /* only real partitions, not whole disks */
        if (is_protected(name)) continue;        /* never offer the running system's partitions */
        snprintf(devs[n++], DEV_LEN, "/dev/%s", name);
    }
    fclose(fp);
    return n;
}

/* Runs blkid without a shell and copies TYPE and LABEL out of its output. */
static void blkid_probe(const char *dev, char *fstype, char *label, size_t size) {
    fstype[0] = label[0] = '\0';
    int p[2];
    if (pipe(p) != 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_WRONLY);
        dup2(p[1], STDOUT_FILENO);
        if (null >= 0) dup2(null, STDERR_FILENO);
        close(p[0]); close(p[1]);
        execlp("blkid", "blkid", "-o", "export", dev, (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    FILE *f = fdopen(p[0], "r");
    if (!f) close(p[0]);
    char line[1024];
    while (f && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = '\0';
        const char *keys[2] = { "TYPE=", "LABEL=" };
        char *dsts[2] = { fstype, label };
        for (int k = 0; k < 2; k++) {
            const char *pos = strstr(line, keys[k]);
            if (dsts[k][0] || !pos || (pos != line && pos[-1] != ' ' && pos[-1] != '\t')) continue;
            pos += strlen(keys[k]);
            int quoted = (*pos == '"');
            if (quoted) pos++;
            size_t n = 0;
            while (*pos && !(quoted && *pos == '"') && n + 1 < size) {
                if (!quoted && *pos == '\\' && pos[1]) pos++;
                dsts[k][n++] = iscntrl((unsigned char)*pos) ? '?' : *pos;
                pos++;
            }
            dsts[k][n] = '\0';
        }
    }
    if (f) fclose(f);
    if (pid > 0) while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

static void part_describe(const char *dev, char *out, size_t size) {
    char fs[128], label[128], sz[32];
    blkid_probe(dev, fs, label, sizeof(fs));
    format_size(sys_value(base_name(dev), "size"), sz, sizeof(sz));
    const char *m = is_mounted(dev) ? " [mounted]" : "";
    if (*fs && *label) snprintf(out, size, "%s — %s, %s, '%s'%s", dev, sz, fs, label, m);
    else if (*fs)      snprintf(out, size, "%s — %s, %s%s", dev, sz, fs, m);
    else               snprintf(out, size, "%s — %s, (no filesystem)%s", dev, sz, m);
}

/* ====================================================================== */
/* Input validation                                                       */
/* ====================================================================== */

/* Parses "20G", "512M", "20 GB", "20GiB". Empty input means "use default" (0).
 * Returns NULL on success or an error message. */
static const char *parse_size_to_sectors(const char *s, unsigned long long *out) {
    *out = 0;
    while (isspace((unsigned char)*s)) s++;
    if (!*s) return NULL;
    /* strtoull accepts a leading '-' and wraps around: reject it up front. */
    if (!isdigit((unsigned char)*s)) return "Size must begin with a number.";
    errno = 0;
    char *end = NULL;
    unsigned long long n = strtoull(s, &end, 10);
    if (errno == ERANGE) return "Number is too large.";
    while (*end == ' ' || *end == '\t') end++;
    char unit = (char)toupper((unsigned char)*end);
    if (unit) end++;
    if (unit && (*end == 'i' || *end == 'I')) end++;
    if (*end == 'B' || *end == 'b') end++;
    while (isspace((unsigned char)*end)) end++;
    if (*end) return "Unexpected trailing characters.";
    unsigned long long mult;
    switch (unit) {
        case 'G':  mult = 2097152ULL; break;
        case 'M':  mult = 2048ULL;    break;
        case '\0': return "Size needs a unit (G or M).";
        default:   return "Unknown unit (use G or M).";
    }
    if (n == 0) return "Size must be greater than zero.";
    if (n > UINT64_MAX / mult) return "Size is too large.";
    *out = n * mult;
    return NULL;
}

/* Same math as the backend: will the root partition be large enough? */
static int layout_fits(const char *disk, unsigned long long data) {
    unsigned long long total = sys_value(base_name(disk), "size");
    struct stat st;
    int uefi = stat("/sys/firmware/efi", &st) == 0 && S_ISDIR(st.st_mode);
    unsigned long long used = ALIGN_SECTORS + (uefi ? ESP_SECTORS_UEFI : 0);
    unsigned long long avail = total > used ? total - used : 0;
    if (data == 0) data = avail / 2;
    return avail > SAFETY_SECTORS && data < avail - SAFETY_SECTORS &&
           avail - data - SAFETY_SECTORS >= MIN_ROOT_SECTORS;
}

static int valid_hostname(const char *h) {
    size_t n = strlen(h);
    if (n == 0 || n > 63 || h[0] == '-' || h[n - 1] == '-') return 0;
    for (; *h; h++)
        if (!isalnum((unsigned char)*h) && *h != '-') return 0;
    return 1;
}

static int valid_username(const char *u) {
    static const char *const reserved[] = {
        "root", "nobody", "messagebus", "wheel", "sudo", "audio", "video", "input", "netdev"
    };
    size_t n = strlen(u);
    if (n == 0 || n > 32) return 0;
    if (!(islower((unsigned char)u[0]) || u[0] == '_')) return 0;
    for (const char *c = u; *c; c++)
        if (!(islower((unsigned char)*c) || isdigit((unsigned char)*c) || *c == '_' || *c == '-')) return 0;
    for (int i = 0; i < N_ELEM(reserved); i++)
        if (strcmp(u, reserved[i]) == 0) return 0;
    return 1;
}

/* ====================================================================== */
/* Wizard pages                                                           */
/* ====================================================================== */

static int page_welcome(void) {
    heading("RezzOS Installer");
    printf("This wizard will install RezzOS onto a disk.\n\n"
           "It will walk you through selecting a target disk, setting up an administrator\n"
           "and user account, and choosing a keyboard layout and console font.\n\n"
           "Commands available at any prompt: :back (previous step), :quit (exit).\n\n");
    char line[16];
    int nav = prompt_line("Press Enter to begin: ", line, sizeof(line), 0);
    return nav == NAV_BACK ? NAV_NEXT : nav;
}

static int page_mode(void) {
    heading("Partition Layout: install mode");
    printf("  1) Erase entire disk (automatic)\n"
           "  2) Manual partitions (dual-boot)\n");
    return prompt_choice(2, cfg.manual, &cfg.manual, NULL);
}

static int select_disk(void) {
    for (;;) {
        static char devs[MAX_DEVS][DEV_LEN];
        int n = list_disks(devs), def = -1, choice = 0, refresh = 0, nav;
        heading("Select Target Disk");
        printf("WARNING: in automatic mode all data on the selected disk will be erased.\n"
               "Disks used by the running system are not listed.\n\n");
        for (int i = 0; i < n; i++) {
            char d[320];
            disk_describe(devs[i], d, sizeof(d));
            printf("  %d) %s\n", i + 1, d);
            if (strcmp(devs[i], cfg.disk) == 0) def = i;
        }
        if (!n) printf("  No suitable disks found.\n");
        printf("  r) Refresh disk list\n");
        nav = prompt_choice(n, def, &choice, &refresh);
        if (nav != NAV_NEXT) return nav;
        if (refresh) continue;
        if (!n) continue;
        snprintf(cfg.disk, sizeof(cfg.disk), "%s", devs[choice]);
        return NAV_NEXT;
    }
}

static int select_data_size(void) {
    for (;;) {
        char line[INPUT_LEN], prompt[INPUT_LEN + 64];
        printf("\nData partition size, e.g. 20G ('half' = half of the disk).\n");
        snprintf(prompt, sizeof(prompt), "Size [%s]: ", *cfg.data_size ? cfg.data_size : "half");
        int nav = prompt_line(prompt, line, sizeof(line), 0);
        if (nav != NAV_NEXT) return nav;
        strip(line);
        if (!*line) snprintf(line, sizeof(line), "%s", cfg.data_size);
        if (strcmp(line, "half") == 0) line[0] = '\0';
        unsigned long long data;
        const char *err = parse_size_to_sectors(line, &data);
        if (err) { printf("Invalid data partition size: %s\n", err); continue; }
        if (!layout_fits(cfg.disk, data)) {
            printf("The disk is too small for this layout: the root partition needs at least 2 GiB.\n"
                   "Use a smaller data partition or a larger disk (:back to choose another disk).\n");
            continue;
        }
        memcpy(cfg.data_size, line, sizeof(cfg.data_size));
        return NAV_NEXT;
    }
}

/* data = 0: root partition, data = 1: data partition. */
static int select_partition(int data) {
    for (;;) {
        static char devs[MAX_DEVS][DEV_LEN];
        char *target = data ? cfg.data_part : cfg.root_part;
        int n = list_partitions(devs), def = -1, choice = 0, refresh = 0, count = 0, nav;
        heading(data ? "Data partition (/mnt/disk)" : "Partition for RezzOS (/)");
        printf("The selected partition will be FORMATTED. On UEFI systems an existing EFI System\n"
               "Partition on the same disk is used and backed up; other systems are not touched.\n\n");
        if (data) {
            printf("  %d) (Do not use)\n", ++count);
            if (strcmp(cfg.data_part, "NONE") == 0) def = 0;
        }
        for (int i = 0; i < n; i++) {
            char d[512];
            if (data && strcmp(devs[i], cfg.root_part) == 0) continue;
            part_describe(devs[i], d, sizeof(d));
            printf("  %d) %s\n", ++count, d);
            if (strcmp(devs[i], target) == 0) def = count - 1;
            /* Compact the array so that it matches the numbers on screen. */
            memmove(devs[count - 1 - data], devs[i], DEV_LEN);
        }
        if (!count) printf("  No suitable partitions found.\n");
        printf("  r) Refresh partition list\n");
        nav = prompt_choice(count, def, &choice, &refresh);
        if (nav != NAV_NEXT) return nav;
        if (refresh || !count) continue;
        snprintf(target, DEV_LEN, "%s", (data && choice == 0) ? "NONE" : devs[choice - data]);
        return NAV_NEXT;
    }
}

/* Runs two sub-steps; ":back" in the second returns to the first. */
static int page_target(void) {
    int step = 0;
    while (step < 2) {
        int nav;
        if (cfg.manual) nav = select_partition(step);
        else nav = step == 0 ? select_disk() : select_data_size();
        if (nav == NAV_QUIT) return nav;
        if (nav == NAV_BACK) { if (step == 0) return nav; step--; }
        else step++;
    }
    return NAV_NEXT;
}

static int ask_text(const char *name, char *value, int (*valid)(const char *), const char *error) {
    for (;;) {
        char line[INPUT_LEN], prompt[INPUT_LEN + 64];
        snprintf(prompt, sizeof(prompt), "%s [%s]: ", name, value);
        int nav = prompt_line(prompt, line, sizeof(line), 0);
        if (nav != NAV_NEXT) return nav;
        if (!*line) snprintf(line, sizeof(line), "%s", value);
        if (valid(line)) { memcpy(value, line, INPUT_LEN); return NAV_NEXT; }
        printf("%s\n", error);
    }
}

static int ask_password(const char *who, char *value) {
    for (;;) {
        char a[INPUT_LEN], b[INPUT_LEN], prompt[96];
        snprintf(prompt, sizeof(prompt), "%s password%s: ", who, *value ? " (Enter = keep)" : "");
        int nav = prompt_line(prompt, a, sizeof(a), 1);
        if (nav == NAV_NEXT && !(*value && !*a)) {
            snprintf(prompt, sizeof(prompt), "Confirm %s password: ", who);
            nav = prompt_line(prompt, b, sizeof(b), 1);
            if (nav == NAV_NEXT && (!*a || strcmp(a, b) != 0)) {
                printf("%s passwords are empty or do not match.\n", who);
                secure_zero(a, sizeof(a));
                secure_zero(b, sizeof(b));
                continue;
            }
            if (nav == NAV_NEXT) memcpy(value, a, sizeof(a));
            secure_zero(b, sizeof(b));
        }
        secure_zero(a, sizeof(a));
        return nav;
    }
}

static int page_users(void) {
    heading("System & User Setup");
    int step = 0;
    while (step < 4) {
        int nav;
        if (step == 0)
            nav = ask_text("Hostname", cfg.hostname, valid_hostname,
                "Invalid hostname. Use 1-63 letters, digits or hyphens (no leading or trailing hyphen).");
        else if (step == 1)
            nav = ask_password("Root", cfg.root_pass);
        else if (step == 2)
            nav = ask_text("Username", cfg.username, valid_username,
                "Invalid username. Use lowercase letters, digits, '_' or '-', starting with a letter or '_'\n"
                "(max 32 characters). System names such as root, wheel or audio are reserved.");
        else
            nav = ask_password("User", cfg.user_pass);
        if (nav == NAV_QUIT) return nav;
        if (nav == NAV_BACK) { if (step == 0) return nav; step--; }
        else step++;
    }
    return NAV_NEXT;
}

static int page_locale(void) {
    int step = 0;
    while (step < 2) {
        int nav;
        if (step == 0) {
            heading("Keyboard layout");
            for (int i = 0; i < N_ELEM(kb_options); i++) printf("  %d) %s\n", i + 1, kb_options[i].label);
            nav = prompt_choice(N_ELEM(kb_options), cfg.kb, &cfg.kb, NULL);
        } else {
            heading("Console font");
            for (int i = 0; i < N_ELEM(font_options); i++) printf("  %d) %s\n", i + 1, font_options[i].label);
            nav = prompt_choice(N_ELEM(font_options), cfg.font, &cfg.font, NULL);
        }
        if (nav == NAV_QUIT) return nav;
        if (nav == NAV_BACK) { if (step == 0) return nav; step--; }
        else step++;
    }
    return NAV_NEXT;
}

static int page_summary(void) {
    char d[512];
    heading("Ready to Install");
    if (!cfg.manual) {
        disk_describe(cfg.disk, d, sizeof(d));
        printf("Mode:           Erase entire disk (automatic partitioning)\n"
               "Target disk:    %s\n"
               "Data partition: %s\n", d, *cfg.data_size ? cfg.data_size : "half of the disk (default)");
    } else {
        printf("Mode:           Manual partitions (dual-boot)\n");
    }
    printf("Hostname:       %s\nUser account:   %s\nKeyboard:       %s\nConsole font:   %s\n",
           cfg.hostname, cfg.username, kb_options[cfg.kb].label, font_options[cfg.font].label);
    if (cfg.manual) {
        part_describe(cfg.root_part, d, sizeof(d));
        printf("\nWill be FORMATTED:\n  /          ->  %s\n", d);
        if (strcmp(cfg.data_part, "NONE") != 0) {
            part_describe(cfg.data_part, d, sizeof(d));
            printf("  /mnt/disk  ->  %s\n", d);
        }
        printf("\nNot touched: all other partitions and the boot loaders of other systems\n"
               "(a copy of the EFI partition is kept in /root/esp-backup).\n");
    }
    printf("\nWARNING: ALL DATA on the selected %s will be erased!\n",
           cfg.manual ? "partitions" : "disk");

    char line[64];
    tcflush(STDIN_FILENO, TCIFLUSH);         /* no accidental type-ahead */
    for (;;) {
        int nav = prompt_line("Type ERASE to install (:back, :quit): ", line, sizeof(line), 0);
        if (nav != NAV_NEXT) return nav;
        if (strcmp(line, "ERASE") == 0) break;
    }
    if (cfg.manual) {
        printf("\nMake sure these are not partitions of another system (for example NixOS)\n"
               "and not the EFI partition.\n");
        int nav = prompt_line("Format them now? [y/N]: ", line, sizeof(line), 0);
        if (nav != NAV_NEXT) return nav;
        if (strcmp(line, "y") != 0 && strcmp(line, "Y") != 0 && strcmp(line, "yes") != 0) return NAV_BACK;
    }
    return NAV_NEXT;
}

/* ====================================================================== */
/* Backend process handling                                               */
/* ====================================================================== */

static int write_all(int fd, const char *p, size_t n) {
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) { if (errno == EINTR) continue; return -1; }
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

static int write_backend_script(void) {
    unlink(BACKEND_TMP_PATH);
    int fd = open(BACKEND_TMP_PATH, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0700);
    if (fd < 0) return -1;
    backend_written = 1;
    if (write_all(fd, backend_script, strlen(backend_script)) != 0) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    return close(fd);
}

/* Child: minimal, explicit environment. Passwords are NOT put in it. */
static void exec_backend(void) {
    char sectors[32];
    unsigned long long data = 0;
    if (!cfg.manual) parse_size_to_sectors(cfg.data_size, &data);
    snprintf(sectors, sizeof(sectors), "%llu", data);

    clearenv();
    setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
    setenv("LC_ALL", "C", 1);
    setenv("INSTALL_MODE", cfg.manual ? "manual" : "auto", 1);
    setenv("CHOSEN_DISK", cfg.manual ? "" : cfg.disk, 1);
    setenv("MANUAL_ROOT", cfg.manual ? cfg.root_part : "", 1);
    setenv("MANUAL_DATA", cfg.manual ? cfg.data_part : "NONE", 1);
    setenv("CFG_HOSTNAME", cfg.hostname, 1);
    setenv("CFG_USERNAME", cfg.username, 1);
    setenv("CFG_KEYMAP", kb_options[cfg.kb].keymap, 1);
    setenv("CFG_KEYMAP_OPT", kb_options[cfg.kb].opt, 1);
    setenv("CFG_FONT", font_options[cfg.font].value, 1);
    setenv("DATA_SECTORS", sectors, 1);

    /* Run through /bin/sh explicitly: /run may be mounted noexec. */
    execl("/bin/sh", "/bin/sh", BACKEND_TMP_PATH, (char *)NULL);
    fprintf(stderr, "Failed to start backend: %s\n", strerror(errno));
    _exit(127);
}

static int status_shown = 0;

static void clear_status(void) {
    if (status_shown) { fputs("\r\033[K", stdout); status_shown = 0; }
}

/* Prints backend output; control bytes are replaced so that tool output
 * cannot send escape sequences to the terminal. */
static void emit(char *buf, size_t n, FILE *log) {
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)buf[i];
        if ((c < 32 && c != '\n' && c != '\t') || c == 127) buf[i] = ' ';
    }
    clear_status();
    fwrite(buf, 1, n, stdout);
    if (log) { fwrite(buf, 1, n, log); fflush(log); }
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* Returns 1 if the installation succeeded. */
static int run_installation(void) {
    int in[2], out[2];
    heading("Installing RezzOS");
    if (pipe2(in, O_CLOEXEC) != 0 || pipe2(out, O_CLOEXEC) != 0) {
        printf("Failed to start backend: %s\n", strerror(errno));
        return 0;
    }
    fflush(stdout);
    pid_t pid = fork();
    if (pid < 0) {
        printf("Failed to start backend: %s\n", strerror(errno));
        return 0;
    }
    if (pid == 0) {
        /* Own session: Ctrl+C reaches only the front end, and an abort can
         * terminate the shell AND its children (cp, mkfs, grub-install...). */
        setsid();
        dup2(in[0], STDIN_FILENO);
        dup2(out[1], STDOUT_FILENO);
        dup2(out[1], STDERR_FILENO);
        signal(SIGPIPE, SIG_DFL);
        exec_backend();
    }
    close(in[0]);
    close(out[1]);

    /* Hand over the passwords through stdin, then wipe our copies. */
    if (write_all(in[1], cfg.root_pass, strlen(cfg.root_pass)) || write_all(in[1], "\n", 1) ||
        write_all(in[1], cfg.user_pass, strlen(cfg.user_pass)) || write_all(in[1], "\n", 1))
        printf("Could not pass the passwords to the backend.\n");
    close(in[1]);
    secure_zero(cfg.root_pass, sizeof(cfg.root_pass));
    secure_zero(cfg.user_pass, sizeof(cfg.user_pass));

    int logfd = open(LOG_PATH, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    FILE *log = logfd >= 0 ? fdopen(logfd, "w") : NULL;
    if (log) printf("The log is also saved to %s. Press Ctrl+C to abort.\n\n", LOG_PATH);

    int fd = out[0], exited = 0, status = 0, aborting = 0, asking = 0, tick = 0, at_bol = 1;
    double start = now(), exit_time = 0, abort_time = 0;
    fcntl(fd, F_SETFL, O_NONBLOCK);

    while (!exited || fd >= 0) {
        struct pollfd p[2] = { { fd, POLLIN, 0 }, { asking ? STDIN_FILENO : -1, POLLIN, 0 } };
        poll(p, 2, 200);

        /* Output is held in the pipe while the abort question is on screen. */
        while (!asking && fd >= 0) {
            char buf[4096];
            ssize_t n = read(fd, buf, sizeof(buf));
            if (n > 0) { at_bol = buf[n - 1] == '\n'; emit(buf, (size_t)n, log); continue; }
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && errno == EAGAIN) break;
            close(fd);
            fd = -1;
        }

        if (!exited && waitpid(pid, &status, WNOHANG) == pid) {
            exited = 1;
            exit_time = now();
            asking = 0;
        }
        /* A stray grandchild kept the pipe open: do not hang forever. */
        if (exited && fd >= 0 && now() - exit_time > 3) { close(fd); fd = -1; }

        int abort_now = 0;
        if (got_term && !aborting && !exited) { got_term = 0; abort_now = 1; }
        if (got_int) {
            got_int = 0;
            if (!aborting && !exited && !asking) {
                asking = 1;
                clear_status();
                tcflush(STDIN_FILENO, TCIFLUSH);
                printf("\nInstallation is in progress. Aborting now may leave the target disk\n"
                       "unbootable. Abort anyway? [y/N]: ");
            }
        }
        if (asking && (p[1].revents & (POLLIN | POLLHUP))) {
            char line[64];
            ssize_t n = read(STDIN_FILENO, line, sizeof(line));
            asking = 0;
            if (n > 0 && (line[0] == 'y' || line[0] == 'Y')) abort_now = 1;
        }
        if (abort_now) {
            /* SIGTERM lets the backend unmount; SIGKILL is the last resort. */
            asking = 0;
            aborting = 1;
            abort_time = now();
            printf("\nAborting, please wait for cleanup...\n");
            kill(-pid, SIGTERM);
        }
        if (aborting && !exited && now() - abort_time > 20) kill(-pid, SIGKILL);

        if (!exited && !asking && at_bol && isatty(STDOUT_FILENO)) {
            int sec = (int)(now() - start);
            printf("\r%c Installation in progress... %02d:%02d\033[K", "|/-\\"[tick++ % 4], sec / 60, sec % 60);
            status_shown = 1;
        }
        fflush(stdout);
    }
    clear_status();

    int ok = !aborting && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    const char *msg = ok ? "\n=== Installation finished successfully ===\n"
                         : "\n=== Installation FAILED — see the log above ===\n";
    fputs(msg, stdout);
    if (log) { fputs(msg, log); fclose(log); }
    return ok;
}

static int run_command(const char *cmd, const char *arg) {
    pid_t pid = fork();
    if (pid == 0) {
        execlp(cmd, cmd, arg, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    if (pid < 0) return 0;
    while (waitpid(pid, &st, 0) < 0)
        if (errno != EINTR) return 0;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

static void offer_reboot(void) {
    char line[16];
    got_int = got_term = 0;
    tcflush(STDIN_FILENO, TCIFLUSH);
    if (prompt_line("Reboot now? [y/N]: ", line, sizeof(line), 0) != NAV_NEXT) return;
    if (line[0] != 'y' && line[0] != 'Y') return;
    sync();
    struct stat st;
    int started;
    if (stat("/run/systemd/system", &st) == 0 && S_ISDIR(st.st_mode))
        started = run_command("systemctl", "reboot");
    else
        started = run_command("reboot", NULL) || run_command("/sbin/reboot", NULL);
    if (!started) printf("Could not run the reboot command. Please reboot manually.\n");
}

/* ====================================================================== */
/* Main                                                                   */
/* ====================================================================== */

int main(int argc, char *argv[]) {
    if (argc > 1) {
        int help = strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0;
        fprintf(help ? stdout : stderr,
                "Usage: %s [-h|--help]\nInteractive installer for RezzOS. Run as root.\n", argv[0]);
        return help ? 0 : 2;
    }
    if (geteuid() != 0) {
        fprintf(stderr, "rezzinstall must be run as root.\n");
        return 1;
    }
    if (!isatty(STDIN_FILENO) || tcgetattr(STDIN_FILENO, &saved_tio) != 0) {
        fprintf(stderr, "rezzinstall needs an interactive terminal.\n");
        return 1;
    }
    have_tio = 1;

    int lock = open(LOCK_PATH, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
        fprintf(stderr, "Cannot lock %s: is another installer already running?\n", LOCK_PATH);
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;        /* no SA_RESTART: prompts must wake up */
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    atexit(cleanup);

    if (write_backend_script() != 0) {
        fprintf(stderr, "Cannot deploy backend %s: %s\n", BACKEND_TMP_PATH, strerror(errno));
        return 1;
    }

    static int (*const pages[])(void) = {
        page_welcome, page_mode, page_target, page_users, page_locale, page_summary
    };
    int page = 0;
    while (page < N_ELEM(pages)) {
        int nav = pages[page]();
        if (nav == NAV_QUIT) {
            printf("Installer closed. Nothing was changed.\n");
            return 1;
        }
        if (nav == NAV_BACK) { if (page > 0) page--; }
        else page++;
    }

    if (!run_installation()) return 1;
    offer_reboot();
    return 0;
}
