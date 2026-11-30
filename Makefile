CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
DESTDIR ?= .
BINDIR = $(DESTDIR)/usr/bin
PKG_CONFIG ?= pkg-config

GTK_EXISTS := $(shell $(PKG_CONFIG) --exists gtk+-3.0 2>/dev/null && echo 1 || echo 0)

STATIC_BINS = $(BINDIR)/setconsolefont $(BINDIR)/swap-offset $(BINDIR)/rtop
GTK_BINS = $(BINDIR)/rezzconfig $(BINDIR)/rcomp $(BINDIR)/rezzinstall $(BINDIR)/rezzabout

.PHONY: all static-tools gtk-tools install build clean

ifeq ($(GTK_EXISTS),1)
all: static-tools gtk-tools
else
all: static-tools
endif

static-tools: $(STATIC_BINS)

gtk-tools: $(GTK_BINS)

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
	$(CC) $(CFLAGS) $< $(shell $(PKG_CONFIG) --cflags --libs gtk+-3.0) -o $@
	chmod +x $@

$(BINDIR)/setconsolefont: src/rtop.c | $(BINDIR)
	$(CC) -O2 -static $< -o $@
	chmod +x $@

$(BINDIR)/rezzabout: src/rezzabout.c | $(BINDIR)
	$(CC) $(CFLAGS) $< $(shell $(PKG_CONFIG) --cflags --libs gtk+-3.0) -o $@
	chmod +x $@

install: all
	@if [ -f "$(BINDIR)/rezzinstall" ]; then ln -sf rezzinstall "$(BINDIR)/installer"; fi
	@if [ -f "$(BINDIR)/rezzabout" ]; then ln -sf rezzabout "$(BINDIR)/about"; fi

build:
	./build.sh

clean:
	rm -rf dl_cache busybox-* linux-* bzImage rootfs.cpio.gz rezzos.iso
	rm -rf /tmp/m /tmp/p /tmp/rezz-mke2fs
