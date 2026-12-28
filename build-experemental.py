from math import e
import os
import sys
import subprocess
from pathlib import Path
import time

repo_path = Path(__file__).resolve().parent
def exit():
    print("Exit...")
    time.sleep(1)
    sys.exit()

def help():
    print("""Functions:
    Change Kernel - Replacing the kernel with a custom one
    Change pkgs - Adding packages to the final ISO
    Start build - Starting ISO build
    Exit - Exit the program
    Clear - Screen cleaning
    """)

def not_found():
    print("Not found")
    help()

def clear():
    os.system("clear")
    print("Cleaning...")
    time.sleep(0.5)
    os.system("clear")

def change_kernel():
    print("Replace the kernel")
    print("Enter the full path to the kernel, for example:\n/home/user/kernel/bzimage <- the kernel MUST be named bzimage")
    kernel_path = str(input("Enter path to kernel:"))
    if os.path.isfile(kernel_path):
        print("File not found")
        return
    if os.path.basename(kernel_path) != "bzimage":
        print("File must be named bzimage")
        return
    try:
        subprocess.run(["cp", f"{kernel_path}", f"{repo_path}"], text=True, check=True)
        print("Done")
    except subprocess.CalledProcessError as e:
        print(f"Error copying file {e.returncode}")
    except FileNotFoundError:
        print("File not found")

def change_pkgs():
    prefix = r'fakeroot ./sbin/apk.static --root "$ROOTFS_DIR"'

    print("Enter the names of the packages you want to preinstall on the system")
    input_pkgs = input("Enter name packages: ").strip()

    if not input_pkgs:
        print("No packages entered. Cancel")
    else:
        print(f"New packages: {input_pkgs}")
        choice = input("Do you want to continue? (y/n): ")
        if choice.strip().lower() == "y":
            build_path = f"{repo_path}/build.sh"
            with open(build_path, "r", encoding="utf-8") as build_file:
                lines = build_file.readlines()
            found = False
            for i, line in enumerate(lines):
                if line.lstrip().startswith(prefix):
                    lines[i] = f"{line.rstrip()}\n".replace("\n", f" {input_pkgs}\n")
                    found = True
                    break
            if found:
                with open(build_path, "w", encoding="utf-8") as build_file:
                    build_file.writelines(lines)
                print("Done")
            else:
                print("Error: target line not found in build.sh")
        else:
            print("Cancel")

def start_build():
    build_script = repo_path / "build.sh"
    print("Do you want to start building the ISO?")
    choice = str(input("y/n:"))
    if choice.lower() == "y":
        build = subprocess.run(["bash", str(build_script)], cwd=repo_path)
        if build.returncode != 0:
            print(f"Error: {build.returncode}")
    else:
        print("The assembly has not begun.")

commands = {
    # Lines:
    "change kernel": change_kernel,
    "start build": start_build,
    "change pkgs": change_pkgs,
    "exit": exit,
    "clear": clear,

    # Numbers:
    "1": change_kernel,
    "2": start_build,
    "3": change_pkgs,
    "9": exit,
    "10": clear
}

print("Welcome to the RezzOS ISO creator.\nHere, you can edit your system—configuring packages\nand much more—before the ISO image is even built.")

while True:
    help()
    command = str(input("Enter:"))
    action = commands.get(command.lower(), not_found)
    action()
