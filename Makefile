CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
DESTDIR ?= .
BINDIR = $(DESTDIR)/usr/bin
PKG_CONFIG ?= pkg-config

GTK_EXISTS := $(shell $(PKG_CONFIG) --exists gtk+-3.0 2>/dev/null && echo 1 || echo 0)
X11_EXISTS := $(shell $(PKG_CONFIG) --exists x11 xft 2>/dev/null && echo 1 || echo 0)

STATIC_BINS = $(BINDIR)/setconsolefont $(BINDIR)/swap-offset $(BINDIR)/rtop
INSTALLER_BINS = $(BINDIR)/rezzinstall
GTK_BINS = $(BINDIR)/rezzconfig $(BINDIR)/rcomp $(BINDIR)/rezzabout
X11_BINS = $(BINDIR)/rterm

.PHONY: all static-tools installer-tools gtk-tools x11-tools install build run clean

ALL_TARGETS = static-tools installer-tools
ifeq ($(GTK_EXISTS),1)
ALL_TARGETS += gtk-tools
endif
ifeq ($(X11_EXISTS),1)
ALL_TARGETS += x11-tools
endif

all: $(ALL_TARGETS)

static-tools: $(STATIC_BINS)

installer-tools: $(INSTALLER_BINS)

gtk-tools: $(GTK_BINS)

x11-tools: $(X11_BINS)

$(BINDIR):
	mkdir -p $(BINDIR)

$(BINDIR)/setconsolefont: src/setconsolefont.c | $(BINDIR)
	$(CC) -O2 -static $< -o $@
	chmod +x $@

$(BINDIR)/swap-offset: src/swap-offset.c | $(BINDIR)
	$(CC) -O2 -nostdlib -static -fno-stack-protector -fno-tree-loop-distribute-patterns $< -o $@
	chmod +x $@

$(BINDIR)/rezzconfig: src/rezzconfig.c | $(BINDIR)
	$(CC) $(CFLAGS) $< $(shell $(PKG_CONFIG) --cflags --libs gtk+-3.0) -o $@
	chmod +x $@

$(BINDIR)/rcomp: src/rcomp.c | $(BINDIR)
	$(CC) $(CFLAGS) $< $(shell $(PKG_CONFIG) --cflags --libs gtk+-3.0) -lX11 -lXcomposite -lXdamage -lXfixes -lXrender -lm -o $@
	chmod +x $@

$(BINDIR)/rezzinstall: src/rezzinstall.c | $(BINDIR)
	$(CC) $(CFLAGS) $< -o $@
	chmod +x $@

$(BINDIR)/rtop: src/rtop.c | $(BINDIR)
	$(CC) -O2 -static $< -o $@
	chmod +x $@

$(BINDIR)/rterm: src/rterm.c | $(BINDIR)
	$(CC) $(CFLAGS) -s $< $(shell $(PKG_CONFIG) --cflags --libs x11 xft) -o $@
	chmod +x $@

$(BINDIR)/rezzabout: src/rezzabout.c | $(BINDIR)
	$(CC) $(CFLAGS) $< $(shell $(PKG_CONFIG) --cflags --libs gtk+-3.0) -o $@
	chmod +x $@

install: all
	@if [ -f "$(BINDIR)/rezzinstall" ]; then ln -sf rezzinstall "$(BINDIR)/installer"; fi
	@if [ -f "$(BINDIR)/rezzabout" ]; then ln -sf rezzabout "$(BINDIR)/about"; fi

build:
	./build.sh

run:
	GDK_BACKEND=x11 qemu-system-x86_64 -enable-kvm -m 4G -smp 4 -cpu host -cdrom rezzos.iso -hda disk.qcow2 -boot d -vga std -usb -device usb-tablet

clean:
	rm -rf dl_cache busybox-* linux-* bzImage rootfs.cpio.gz rezzos.iso
	rm -rf /tmp/m /tmp/p /tmp/rezz-mke2fs
