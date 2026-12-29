/*
 * rterm: a minimal terminal for X11 (Xlib + Xft) with no extra dependencies.
 *
 * Build (Linux, glibc/musl):
 *   cc -O2 -s -o rterm rterm.c $(pkg-config --cflags --libs x11 xft) -lutil
 */
#define _GNU_SOURCE
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xft/Xft.h>
#include <X11/keysym.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <sys/types.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <libutil.h>
#elif defined(__OpenBSD__) || defined(__NetBSD__)
#include <sys/types.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <util.h>
#else
#include <pty.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define DEF 0xFF000000u /* "default color" */
#define FRAME_MS 16     /* redraw no more than ~60 times per second */

typedef struct { uint32_t c, fg, bg; uint8_t a; } Cell;
enum { A_BOLD = 1, A_UL = 2, A_REV = 4 };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ───────────────────────────── configuration ───────────────────────────── */

static struct {
    char font[128], shell[128], title[64];
    int width, height; /* window size in pixels */
    int cols, rows;    /* size in characters; if > 0, overrides width/height */
    int pad, scrollback;
    double opacity;
    uint32_t fg, bg, cursor, pal[256];
} cfg = {
    .font = "monospace:size=11", .title = "rterm",
    .width = 640, .height = 480, .pad = 4, .scrollback = 2000,
    .opacity = 1.0,
    .fg = 0xffffff, .bg = 0x000000, .cursor = 0xffffff,
};

/* GitHub Dark ANSI palette */
static const uint32_t base16[16] = {
    0x484f58, 0xff7b72, 0x3fb950, 0xd29922, 0x58a6ff, 0xbc8cff, 0x39c5cf, 0xb1bac4,
    0x6e7681, 0xffa198, 0x56d364, 0xe3b341, 0x79c0ff, 0xd2a8ff, 0x56d4dd, 0xf0f6fc,
};

static void init_palette(void) {
    static const int lv[6] = {0, 95, 135, 175, 215, 255};
    for (int i = 0; i < 16; i++) cfg.pal[i] = base16[i];
    for (int i = 0; i < 216; i++)
        cfg.pal[16 + i] = lv[i / 36] << 16 | lv[i / 6 % 6] << 8 | lv[i % 6];
    for (int i = 0; i < 24; i++) {
        int g = 8 + 10 * i;
        cfg.pal[232 + i] = g << 16 | g << 8 | g;
    }
}

static void write_default(FILE *f) {
    fprintf(f,
        "# rterm configuration\n"
        "# Lines have the form  key = value. Colors: #rrggbb\n\n"
        "# Font in fontconfig format (for example: JetBrains Mono:size=12)\n"
        "font = %s\n"
        "# Shell (empty = $SHELL)\n"
        "shell =\n"
        "title = %s\n\n"
        "# Window size and padding in pixels\n"
        "width = %d\n"
        "height = %d\n"
        "padding = %d\n"
        "# Optional size in characters (overrides width/height)\n"
        "# columns = 80\n"
        "# rows = 24\n"
        "opacity = %.2f\n\n"
        "# Scrollback history lines (0 = disabled)\n"
        "scrollback = %d\n\n"
        "foreground = #%06x\n"
        "background = #%06x\n"
        "cursor = #%06x\n\n"
        "# Palette: 0-7 normal, 8-15 bright\n",
        cfg.font, cfg.title, cfg.width, cfg.height, cfg.pad, cfg.opacity, cfg.scrollback,
        cfg.fg, cfg.bg, cfg.cursor);
    for (int i = 0; i < 16; i++) fprintf(f, "color%d = #%06x\n", i, base16[i]);
}

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

static int parse_color(const char *s, uint32_t *out) {
    if (*s == '#') s++;
    char *e;
    unsigned long v = strtoul(s, &e, 16);
    if (e - s != 6 || (*e && !isspace((unsigned char)*e))) return 0;
    *out = (uint32_t)v;
    return 1;
}

static void load_config(void) {
    char dir[400], path[450], line[256];
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(dir, sizeof dir, "%s/rterm", x);
    else snprintf(dir, sizeof dir, "%s/.config/rterm", h ? h : ".");
    snprintf(path, sizeof path, "%s/rterm.conf", dir);

    FILE *f = fopen(path, "r");
    if (!f) { /* first run: create the directory and the default config */
        char parent[400];
        snprintf(parent, sizeof parent, "%s", dir);
        char *s = strrchr(parent, '/');
        if (s) { *s = 0; mkdir(parent, 0755); }
        mkdir(dir, 0755);
        if ((f = fopen(path, "w"))) { write_default(f); fclose(f); }
        return;
    }
    while (fgets(line, sizeof line, f)) {
        char *k = trim(line);
        if (*k == '#' || !*k) continue;
        char *eq = strchr(k, '=');
        if (!eq) continue;
        *eq = 0;
        k = trim(k);
        char *v = trim(eq + 1);
        uint32_t c;
        int n;
        if (!strcmp(k, "font")) snprintf(cfg.font, sizeof cfg.font, "%s", v);
        else if (!strcmp(k, "shell")) snprintf(cfg.shell, sizeof cfg.shell, "%s", v);
        else if (!strcmp(k, "title")) snprintf(cfg.title, sizeof cfg.title, "%s", v);
        else if (!strcmp(k, "width")) cfg.width = atoi(v) > 0 ? clampi(atoi(v), 1, 16384) : cfg.width;
        else if (!strcmp(k, "height")) cfg.height = atoi(v) > 0 ? clampi(atoi(v), 1, 16384) : cfg.height;
        else if (!strcmp(k, "columns")) cfg.cols = atoi(v) > 0 ? atoi(v) : cfg.cols;
        else if (!strcmp(k, "rows")) cfg.rows = atoi(v) > 0 ? atoi(v) : cfg.rows;
        else if (!strcmp(k, "padding")) cfg.pad = atoi(v) >= 0 ? atoi(v) : cfg.pad;
        else if (!strcmp(k, "opacity")) { double o = atof(v); cfg.opacity = o < 0.1 ? 0.1 : o > 1.0 ? 1.0 : o; }
        else if (!strcmp(k, "scrollback")) cfg.scrollback = clampi(atoi(v), 0, 100000);
        else if (!strcmp(k, "foreground") && parse_color(v, &c)) cfg.fg = c;
        else if (!strcmp(k, "background") && parse_color(v, &c)) cfg.bg = c;
        else if (!strcmp(k, "cursor") && parse_color(v, &c)) cfg.cursor = c;
        else if (!strncmp(k, "color", 5) && isdigit((unsigned char)k[5]) &&
                 (n = atoi(k + 5)) >= 0 && n < 256 && parse_color(v, &c))
            cfg.pal[n] = c;
    }
    fclose(f);
}

/* ───────────────────────────── terminal state ───────────────────────────── */

static Cell *scr, *main_buf, *alt_buf;
static int cols, rows, cx, cy, top, bot, scx, scy, acx, acy;
static int wrap_pending, cursor_vis = 1, alt, appcur, bracket, autowrap = 1, gfx;
static uint32_t cur_fg = DEF, cur_bg = DEF;
static uint8_t cur_a;
static int pty = -1;
static int dirty, sb_off, sel_on, focused = 1;

/* scrollback: a ring of lines, with the empty tail of each line trimmed */
static Cell **hist;
static int *hlen, hmax, hcount, hhead;

static void ptywrite(const char *s, int n) {
    while (n > 0) {
        ssize_t w = write(pty, s, n);
        if (w < 0) { if (errno == EINTR) continue; return; }
        s += w;
        n -= (int)w;
    }
}

/* user input: returns the view to the live screen */
static void kput(const char *s, int n) {
    if (sb_off) { sb_off = 0; dirty = 1; }
    ptywrite(s, n);
}

static int hist_idx(int k) { return ((hhead - hcount + k) % hmax + hmax) % hmax; }

static void hist_push(const Cell *row, int n) {
    if (!hmax) return;
    while (n > 0 && row[n - 1].c == ' ' && row[n - 1].bg == DEF && !(row[n - 1].a & (A_REV | A_UL))) n--;
    int i = hhead;
    if (hcount == hmax) free(hist[i]);
    else hcount++;
    hist[i] = n ? malloc((size_t)n * sizeof(Cell)) : NULL;
    if (hist[i]) memcpy(hist[i], row, (size_t)n * sizeof(Cell));
    else n = 0;
    hlen[i] = n;
    hhead = (hhead + 1) % hmax;
    if (sb_off > 0 && sb_off < hcount) sb_off++; /* keep the view in place while new output arrives */
}

static void hist_clear(void) {
    for (int i = 0; i < hmax; i++) { free(hist[i]); hist[i] = NULL; hlen[i] = 0; }
    hcount = hhead = sb_off = 0;
    dirty = 1;
}

static Cell vcell(int x, int y) {
    static const Cell empty = {' ', DEF, DEF, 0};
    int v = y - sb_off;
    if (v >= 0) return scr[v * cols + x];
    int k = hcount + v;
    if (k < 0) return empty;
    int i = hist_idx(k);
    return (hist[i] && x < hlen[i]) ? hist[i][x] : empty;
}

static Cell blank(void) { return (Cell){' ', DEF, cur_bg, 0}; }

static void fill(int a, int b) {
    Cell bl = blank();
    for (int i = a; i < b; i++) scr[i] = bl;
}

static void scroll_up(int n) {
    if (n > bot - top + 1) n = bot - top + 1;
    if (n <= 0) return;
    if (!alt && top == 0)
        for (int i = 0; i < n; i++) hist_push(&scr[i * cols], cols);
    memmove(&scr[top * cols], &scr[(top + n) * cols], (size_t)(bot - top + 1 - n) * cols * sizeof(Cell));
    fill((bot - n + 1) * cols, (bot + 1) * cols);
}

static void scroll_down(int n) {
    if (n > bot - top + 1) n = bot - top + 1;
    if (n <= 0) return;
    memmove(&scr[(top + n) * cols], &scr[top * cols], (size_t)(bot - top + 1 - n) * cols * sizeof(Cell));
    fill(top * cols, (top + n) * cols);
}

static void newline(void) {
    wrap_pending = 0;
    if (cy == bot) scroll_up(1);
    else if (cy < rows - 1) cy++;
}

/* DEC Special Graphics (ESC ( 0): characters 0x60..0x7e -> line drawing */
static const uint32_t gfxmap[31] = {
    0x25C6, 0x2592, 0x2409, 0x240C, 0x240D, 0x240A, 0x00B0, 0x00B1,
    0x2424, 0x240B, 0x2518, 0x2510, 0x250C, 0x2514, 0x253C, 0x23BA,
    0x23BB, 0x2500, 0x23BC, 0x23BD, 0x251C, 0x2524, 0x2534, 0x252C,
    0x2502, 0x2264, 0x2265, 0x03C0, 0x2260, 0x00A3, 0x00B7,
};

static void put(uint32_t ch) {
    if (gfx && ch >= 0x60 && ch <= 0x7e) ch = gfxmap[ch - 0x60];
    if (wrap_pending) { cx = 0; newline(); }
    scr[cy * cols + cx] = (Cell){ch, cur_fg, cur_bg, cur_a};
    if (cx == cols - 1) { if (autowrap) wrap_pending = 1; }
    else cx++;
}

static void setalt(int on, int save) {
    if (on == alt) return;
    sb_off = 0;
    if (on) {
        if (save) { acx = cx; acy = cy; }
        scr = alt_buf;
        alt = 1;
        top = 0; bot = rows - 1;
        fill(0, rows * cols);
    } else {
        scr = main_buf;
        alt = 0;
        top = 0; bot = rows - 1;
        if (save) { cx = clampi(acx, 0, cols - 1); cy = clampi(acy, 0, rows - 1); }
    }
    wrap_pending = 0;
    dirty = 1;
}

static void reset_term(void) {
    cur_fg = cur_bg = DEF; cur_a = 0;
    top = 0; bot = rows - 1; cx = cy = 0;
    wrap_pending = 0; cursor_vis = 1; appcur = 0; bracket = 0; autowrap = 1; gfx = 0;
    setalt(0, 0);
    fill(0, rows * cols);
}

/* ───────────────────────────── escape sequence parser ───────────────────────────── */

enum { S_G, S_ESC, S_CSI, S_OSC, S_OSCE, S_SKIP, S_CS };
static int st = S_G;
static int par[16], np, cur, have, priv, inter, cs_target;
static char osc[256];
static int osclen;
static uint32_t u_cp;
static int u_need;

static Display *dpy;
static Window win;

static void set_title(const char *t) {
    Xutf8SetWMProperties(dpy, win, t, t, NULL, 0, NULL, NULL, NULL);
}

static void sgr(void) {
    if (!np) { np = 1; par[0] = 0; }
    for (int i = 0; i < np; i++) {
        int v = par[i];
        if (v == 0) { cur_fg = cur_bg = DEF; cur_a = 0; }
        else if (v == 1) cur_a |= A_BOLD;
        else if (v == 4) cur_a |= A_UL;
        else if (v == 7) cur_a |= A_REV;
        else if (v == 22) cur_a &= ~A_BOLD;
        else if (v == 24) cur_a &= ~A_UL;
        else if (v == 27) cur_a &= ~A_REV;
        else if (v >= 30 && v <= 37) cur_fg = cfg.pal[v - 30];
        else if (v >= 40 && v <= 47) cur_bg = cfg.pal[v - 40];
        else if (v >= 90 && v <= 97) cur_fg = cfg.pal[v - 90 + 8];
        else if (v >= 100 && v <= 107) cur_bg = cfg.pal[v - 100 + 8];
        else if (v == 39) cur_fg = DEF;
        else if (v == 49) cur_bg = DEF;
        else if (v == 38 || v == 48) {
            uint32_t *t = v == 38 ? &cur_fg : &cur_bg;
            if (i + 2 < np && par[i + 1] == 5) { *t = cfg.pal[par[i + 2] & 255]; i += 2; }
            else if (i + 4 < np && par[i + 1] == 2) {
                *t = (par[i + 2] & 255) << 16 | (par[i + 3] & 255) << 8 | (par[i + 4] & 255);
                i += 4;
            }
        }
    }
}

static void modes(int on) {
    for (int i = 0; i < np; i++) {
        if (priv != '?') continue;
        switch (par[i]) {
        case 1: appcur = on; break;
        case 7: autowrap = on; break;
        case 25: cursor_vis = on; break;
        case 47: case 1047: setalt(on, 0); break;
        case 1049: setalt(on, 1); break;
        case 2004: bracket = on; break;
        }
    }
}

static void csi(unsigned char f) {
    if (inter) return;
    /* private sequences (CSI > m, CSI ? u, etc.) must not run as regular ones */
    if (priv && f != 'h' && f != 'l') return;
#define P(i, d) ((i) < np && par[i] > 0 ? par[i] : (d))
    int n = P(0, 1);
    char buf[32];
    /* a pending line wrap is reset only by commands that move the cursor */
    if (!strchr("mhlnscJKX", f)) wrap_pending = 0;
    switch (f) {
    case 'A': cy = clampi(cy - n, 0, rows - 1); break;
    case 'B': case 'e': cy = clampi(cy + n, 0, rows - 1); break;
    case 'C': case 'a': cx = clampi(cx + n, 0, cols - 1); break;
    case 'D': cx = clampi(cx - n, 0, cols - 1); break;
    case 'E': cx = 0; cy = clampi(cy + n, 0, rows - 1); break;
    case 'F': cx = 0; cy = clampi(cy - n, 0, rows - 1); break;
    case 'G': case '`': cx = clampi(n - 1, 0, cols - 1); break;
    case 'd': cy = clampi(n - 1, 0, rows - 1); break;
    case 'H': case 'f': cy = clampi(P(0, 1) - 1, 0, rows - 1); cx = clampi(P(1, 1) - 1, 0, cols - 1); break;
    case 'J': {
        int m = np ? par[0] : 0;
        if (m == 0) fill(cy * cols + cx, rows * cols);
        else if (m == 1) fill(0, cy * cols + cx + 1);
        else if (m == 2) fill(0, rows * cols);
        else if (m == 3) hist_clear();
        break;
    }
    case 'K': {
        int m = np ? par[0] : 0;
        if (m == 0) fill(cy * cols + cx, (cy + 1) * cols);
        else if (m == 1) fill(cy * cols, cy * cols + cx + 1);
        else fill(cy * cols, (cy + 1) * cols);
        break;
    }
    case 'L': if (cy >= top && cy <= bot) { int t = top; top = cy; scroll_down(n); top = t; } break;
    case 'M': if (cy >= top && cy <= bot) { int t = top; top = cy; scroll_up(n); top = t; } break;
    case 'S': scroll_up(n); break;
    case 'T': scroll_down(n); break;
    case 'P': {
        n = clampi(n, 1, cols - cx);
        Cell *r = &scr[cy * cols];
        memmove(&r[cx], &r[cx + n], (size_t)(cols - cx - n) * sizeof(Cell));
        fill(cy * cols + cols - n, (cy + 1) * cols);
        break;
    }
    case '@': {
        n = clampi(n, 1, cols - cx);
        Cell *r = &scr[cy * cols];
        memmove(&r[cx + n], &r[cx], (size_t)(cols - cx - n) * sizeof(Cell));
        fill(cy * cols + cx, cy * cols + cx + n);
        break;
    }
    case 'X': n = clampi(n, 1, cols - cx); fill(cy * cols + cx, cy * cols + cx + n); break;
    case 'm': sgr(); break;
    case 'h': modes(1); break;
    case 'l': modes(0); break;
    case 'r': {
        int t = P(0, 1) - 1, b = P(1, rows) - 1;
        if (t < b && b < rows) { top = t; bot = b; }
        cx = 0; cy = 0;
        break;
    }
    case 's': scx = cx; scy = cy; break;
    case 'u': cx = clampi(scx, 0, cols - 1); cy = clampi(scy, 0, rows - 1); break;
    case 'n':
        if (np && par[0] == 5) ptywrite("\033[0n", 4);
        else if (np && par[0] == 6) {
            snprintf(buf, sizeof buf, "\033[%d;%dR", cy + 1, cx + 1);
            ptywrite(buf, (int)strlen(buf));
        }
        break;
    case 'c': ptywrite("\033[?6c", 5); break;
    }
#undef P
}

static void control(unsigned char b) {
    switch (b) {
    case '\n': case '\v': case '\f': newline(); break;
    case '\r': cx = 0; wrap_pending = 0; break;
    case '\b': if (cx > 0) cx--; wrap_pending = 0; break;
    case '\t': cx = clampi((cx / 8 + 1) * 8, 0, cols - 1); wrap_pending = 0; break;
    }
}

static void esc(unsigned char b) {
    st = S_G;
    switch (b) {
    case '[': st = S_CSI; np = cur = have = priv = inter = 0; return;
    case ']': st = S_OSC; osclen = 0; return;
    case '(': st = S_CS; cs_target = 0; return;
    case ')': case '*': case '+': st = S_CS; cs_target = 1; return;
    case '#': case '%': st = S_SKIP; return;
    case 'M': wrap_pending = 0; if (cy == top) scroll_down(1); else if (cy > 0) cy--; break;
    case 'D': newline(); break;
    case 'E': cx = 0; newline(); break;
    case '7': scx = cx; scy = cy; break;
    case '8': wrap_pending = 0; cx = clampi(scx, 0, cols - 1); cy = clampi(scy, 0, rows - 1); break;
    case 'c': reset_term(); break;
    }
}

static void osc_end(void) {
    osc[osclen] = 0;
    if ((osc[0] == '0' || osc[0] == '2') && osc[1] == ';') set_title(osc + 2);
}

static void feed(unsigned char b) {
    switch (st) {
    case S_OSC:
        if (b == 7) { osc_end(); st = S_G; }
        else if (b == 27) st = S_OSCE;
        else if (osclen < (int)sizeof osc - 1) osc[osclen++] = b;
        return;
    case S_OSCE: osc_end(); st = S_G; return;
    case S_SKIP: st = S_G; return;
    case S_CS: if (cs_target == 0) gfx = (b == '0'); st = S_G; return;
    case S_ESC: esc(b); return;
    case S_CSI:
        if (b == 27) { st = S_ESC; return; }
        if (b < 32) { control(b); return; }
        if (b >= '0' && b <= '9') { cur = cur * 10 + (b - '0'); if (cur > 99999) cur = 99999; have = 1; }
        else if (b == ';' || b == ':') { if (np < 16) par[np++] = cur; cur = have = 0; }
        else if (b >= 0x3c && b <= 0x3f) priv = b;
        else if (b >= 0x20 && b <= 0x2f) inter = 1;
        else if (b >= 0x40 && b <= 0x7e) {
            if ((have || np) && np < 16) par[np++] = cur;
            csi(b);
            st = S_G;
        }
        return;
    }
    /* S_G */
    if (b >= 0x80) {
        if (b >= 0xC0) { u_need = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : 1; u_cp = b & (0x3F >> u_need); }
        else if (u_need) { u_cp = (u_cp << 6) | (b & 0x3F); if (!--u_need) put(u_cp); }
        return;
    }
    u_need = 0;
    if (b == 27) st = S_ESC;
    else if (b >= 32 && b != 127) put(b);
    else control(b);
}

/* ───────────────────────────── X11: rendering ───────────────────────────── */

static Visual *vis;
static Colormap cmap;
static XftFont *font, *fbold;
static XftDraw *xd;
static Pixmap pix;
static GC gc;
static int cw, chh, winw, winh, depth;
static double font_zoom = 0.0;
static XIM xim;
static XIC xic;
static Atom a_utf8, a_clip, a_targets, a_paste, a_wmdel;

/* selection */
static int sel_drag, sax, say, sbx, sby;
static char *seltext;

static void getcol_a(uint32_t rgb, uint16_t a, XftColor *c) {
    uint32_t r8 = (rgb >> 16) & 255, g8 = (rgb >> 8) & 255, b8 = rgb & 255;
    if (depth == 32 && a != 0xffff) {
        r8 = (r8 * a) / 0xffff;
        g8 = (g8 * a) / 0xffff;
        b8 = (b8 * a) / 0xffff;
    }
    XRenderColor r = {(uint16_t)(r8 * 257), (uint16_t)(g8 * 257), (uint16_t)(b8 * 257), a};
    XftColorAllocValue(dpy, vis, cmap, &r, c);
}

static void getcol(uint32_t rgb, XftColor *c) {
    getcol_a(rgb, 0xffff, c);
}

static uint16_t bg_alpha(void) {
    return depth == 32 ? (uint16_t)(cfg.opacity * 65535.0) : 0xffff;
}

static void sel_range(int *a, int *b) {
    int i = say * cols + sax, j = sby * cols + sbx;
    if (i > j) { int t = i; i = j; j = t; }
    *a = i; *b = j;
}

static int insel(int x, int y) {
    if (!sel_on) return 0;
    int a, b, i = y * cols + x;
    sel_range(&a, &b);
    return i >= a && i <= b;
}

static void draw(void) {
    XftColor fg, bg;
    getcol_a(cfg.bg, bg_alpha(), &bg);
    XftDrawRect(xd, &bg, 0, 0, winw, winh);
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < cols; x++) {
            Cell c = vcell(x, y);
            uint32_t f = c.fg == DEF ? cfg.fg : c.fg, b = c.bg == DEF ? cfg.bg : c.bg, t;
            if (c.a & A_REV) { t = f; f = b; b = t; }
            if (insel(x, y)) { t = f; f = b; b = t; }
            int here = cursor_vis && !sb_off && x == cx && y == cy;
            if (here && focused) { b = cfg.cursor; f = cfg.bg; }
            int px = cfg.pad + x * cw, py = cfg.pad + y * chh;
            if (b != cfg.bg) { getcol(b, &bg); XftDrawRect(xd, &bg, px, py, cw, chh); }
            if (c.c != ' ' && c.c) {
                getcol(f, &fg);
                FcChar32 chr = c.c;
                XftDrawString32(xd, &fg, (c.a & A_BOLD) ? fbold : font, px, py + font->ascent, &chr, 1);
            }
            if (c.a & A_UL) { getcol(f, &fg); XftDrawRect(xd, &fg, px, py + chh - 1, cw, 1); }
            if (here && !focused) { /* cursor outline in an unfocused window */
                getcol(cfg.cursor, &fg);
                XftDrawRect(xd, &fg, px, py, cw, 1);
                XftDrawRect(xd, &fg, px, py + chh - 1, cw, 1);
                XftDrawRect(xd, &fg, px, py, 1, chh);
                XftDrawRect(xd, &fg, px + cw - 1, py, 1, chh);
            }
        }
    }
    XCopyArea(dpy, pix, win, gc, 0, 0, winw, winh, 0, 0);
    XFlush(dpy);
}

/* ───────────────────────────── sizing ───────────────────────────── */

static Cell *mkbuf(int c, int r) {
    Cell *b = malloc(sizeof(Cell) * c * r);
    if (!b) exit(1);
    for (int i = 0; i < c * r; i++) b[i] = (Cell){' ', DEF, DEF, 0};
    return b;
}

static Cell *remap(Cell *o, int oc, int orr, int nc, int nr, int shift) {
    Cell *n = mkbuf(nc, nr);
    int w = oc < nc ? oc : nc;
    for (int y = 0; y < nr; y++) {
        int sy = y + shift;
        if (sy < 0 || sy >= orr) continue;
        memcpy(&n[y * nc], &o[sy * oc], (size_t)w * sizeof(Cell));
    }
    free(o);
    return n;
}

static void resize(int nc, int nr) {
    if (nc < 1) nc = 1;
    if (nr < 1) nr = 1;
    if (nc == cols && nr == rows) return;
    int shift = (!alt && cy >= nr) ? cy - nr + 1 : 0;
    /* lines pushed off the top when the window shrinks go to scrollback */
    for (int i = 0; i < shift && i < rows; i++) hist_push(&main_buf[i * cols], cols);
    main_buf = remap(main_buf, cols, rows, nc, nr, shift);
    alt_buf = remap(alt_buf, cols, rows, nc, nr, 0);
    cols = nc; rows = nr;
    scr = alt ? alt_buf : main_buf;
    cy = clampi(cy - shift, 0, rows - 1);
    cx = clampi(cx, 0, cols - 1);
    top = 0; bot = rows - 1;
    wrap_pending = 0; sel_on = 0;
    if (sb_off > hcount) sb_off = hcount;
    struct winsize ws = {rows, cols, cols * cw, rows * chh};
    if (pty >= 0) ioctl(pty, TIOCSWINSZ, &ws);
}

/* Size hints. The base size includes the leftover pixels that do not fit a
 * whole cell, so the window manager does not shrink e.g. a 640x480 window. */
static void fill_size_hints(XSizeHints *sh) {
    int rw = winw - 2 * cfg.pad, rh = winh - 2 * cfg.pad;
    sh->flags |= PResizeInc | PBaseSize | PMinSize;
    sh->width_inc = cw; sh->height_inc = chh;
    sh->base_width = 2 * cfg.pad + (rw > 0 ? rw % cw : 0);
    sh->base_height = 2 * cfg.pad + (rh > 0 ? rh % chh : 0);
    sh->min_width = sh->base_width + cw; sh->min_height = sh->base_height + chh;
}

static void newpix(void) {
    if (pix) XFreePixmap(dpy, pix);
    pix = XCreatePixmap(dpy, win, winw, winh, depth);
    if (xd) XftDrawChange(xd, pix);
    else xd = XftDrawCreate(dpy, pix, vis, cmap);
}

static void view_scroll(int d) {
    if (alt) return;
    int n = clampi(sb_off + d, 0, hcount);
    if (n != sb_off) { sb_off = n; sel_on = 0; dirty = 1; }
}

/* ───────────────────────────── selection / clipboard ───────────────────────────── */

static int utf8enc(uint32_t c, char *o) {
    if (c < 0x80) { o[0] = c; return 1; }
    if (c < 0x800) { o[0] = 0xC0 | c >> 6; o[1] = 0x80 | (c & 63); return 2; }
    if (c < 0x10000) { o[0] = 0xE0 | c >> 12; o[1] = 0x80 | ((c >> 6) & 63); o[2] = 0x80 | (c & 63); return 3; }
    o[0] = 0xF0 | c >> 18; o[1] = 0x80 | ((c >> 12) & 63); o[2] = 0x80 | ((c >> 6) & 63); o[3] = 0x80 | (c & 63);
    return 4;
}

static void sel_copy(void) {
    int a, b;
    sel_range(&a, &b);
    free(seltext);
    seltext = malloc((size_t)(b - a + 1) * 4 + rows + 2);
    if (!seltext) return;
    char *p = seltext;
    for (int i = a; i <= b; i++) {
        Cell c = vcell(i % cols, i / cols);
        p += utf8enc(c.c ? c.c : ' ', p);
        if (i % cols == cols - 1 || i == b) {
            while (p > seltext && p[-1] == ' ') p--;
            if (i != b) *p++ = '\n';
        }
    }
    *p = 0;
    XSetSelectionOwner(dpy, XA_PRIMARY, win, CurrentTime);
}

static void paste(Atom which) {
    XConvertSelection(dpy, which, a_utf8, a_paste, win, CurrentTime);
}

static void on_selection_notify(XSelectionEvent *e) {
    if (e->property == None) { /* the owner does not support UTF-8, try a plain string */
        if (e->target == a_utf8) XConvertSelection(dpy, e->selection, XA_STRING, a_paste, win, CurrentTime);
        return;
    }
    Atom t; int f; unsigned long n, rem; unsigned char *d = NULL;
    if (XGetWindowProperty(dpy, win, a_paste, 0, 1 << 20, True, AnyPropertyType, &t, &f, &n, &rem, &d) == Success && d) {
        for (unsigned long i = 0; i < n; i++) {
            if (d[i] == '\n') d[i] = '\r';
            else if (bracket && d[i] == 27) d[i] = ' '; /* prevent escaping from bracketed paste */
        }
        if (bracket) kput("\033[200~", 6);
        kput((char *)d, (int)n);
        if (bracket) kput("\033[201~", 6);
        XFree(d);
    }
}

static void on_selection_request(XSelectionRequestEvent *r) {
    XSelectionEvent s = {0};
    s.type = SelectionNotify; s.requestor = r->requestor; s.selection = r->selection;
    s.target = r->target; s.time = r->time; s.property = None;
    if (r->target == a_targets) {
        Atom t[3] = {a_utf8, XA_STRING, a_targets};
        XChangeProperty(dpy, r->requestor, r->property, XA_ATOM, 32, PropModeReplace, (unsigned char *)t, 3);
        s.property = r->property;
    } else if ((r->target == a_utf8 || r->target == XA_STRING) && seltext) {
        XChangeProperty(dpy, r->requestor, r->property, r->target, 8, PropModeReplace,
                        (unsigned char *)seltext, (int)strlen(seltext));
        s.property = r->property;
    }
    XSendEvent(dpy, r->requestor, True, 0, (XEvent *)&s);
}

/* ───────────────────────────── keyboard ───────────────────────────── */

static const struct { KeySym k; char t; int n; } keys[] = {
    {XK_Up, 'A', 0}, {XK_Down, 'B', 0}, {XK_Right, 'C', 0}, {XK_Left, 'D', 0},
    {XK_Home, 'H', 0}, {XK_End, 'F', 0},
    {XK_F1, 'P', 0}, {XK_F2, 'Q', 0}, {XK_F3, 'R', 0}, {XK_F4, 'S', 0},
    {XK_Insert, '~', 2}, {XK_Delete, '~', 3}, {XK_Prior, '~', 5}, {XK_Next, '~', 6},
    {XK_F5, '~', 15}, {XK_F6, '~', 17}, {XK_F7, '~', 18}, {XK_F8, '~', 19},
    {XK_F9, '~', 20}, {XK_F10, '~', 21}, {XK_F11, '~', 23}, {XK_F12, '~', 24},
};

static void load_fonts(int scrn, double delta) {
    if (delta == 0.0) font_zoom = 0.0;
    else font_zoom += delta;
    if (font_zoom < -6.0) font_zoom = -6.0;
    if (font_zoom > 24.0) font_zoom = 24.0;

    char base[128], fn[160], bn[176];
    snprintf(base, sizeof base, "%s", cfg.font);
    double sz = 11.0;
    char *sp = strstr(base, ":size=");
    if (!sp) sp = strstr(base, ":pixelsize=");
    if (sp) {
        char *val = strchr(sp, '=') + 1;
        double parsed = atof(val);
        if (parsed > 0.0) sz = parsed;
        char *next = strchr(val, ':');
        if (next) memmove(sp, next, strlen(next) + 1);
        else *sp = 0;
    }
    double nsz = sz + font_zoom > 4.0 ? sz + font_zoom : 4.0;
    snprintf(fn, sizeof fn, "%s:size=%.1f", base, nsz);
    snprintf(bn, sizeof bn, "%s:size=%.1f:bold", base, nsz);

    XftFont *nf = XftFontOpenName(dpy, scrn, fn);
    if (!nf) nf = XftFontOpenName(dpy, scrn, cfg.font);
    if (!nf) nf = XftFontOpenName(dpy, scrn, "monospace:size=11");
    if (!nf) return;

    if (fbold && fbold != font) XftFontClose(dpy, fbold);
    if (font) XftFontClose(dpy, font);
    font = nf;

    fbold = XftFontOpenName(dpy, scrn, bn);
    if (!fbold) fbold = font;

    XGlyphInfo gi;
    XftTextExtents8(dpy, font, (const FcChar8 *)"M", 1, &gi);
    cw = gi.xOff > 0 ? gi.xOff : font->max_advance_width;
    chh = font->ascent + font->descent;
}

static void zoom_font(double delta) {
    load_fonts(DefaultScreen(dpy), delta);
    XSizeHints *sh = XAllocSizeHints();
    fill_size_hints(sh);
    XSetWMNormalHints(dpy, win, sh);
    XFree(sh);
    resize((winw - 2 * cfg.pad) / cw, (winh - 2 * cfg.pad) / chh);
    dirty = 1;
}

static void key(XKeyEvent *k) {
    char buf[64], out[32];
    KeySym ks = NoSymbol;
    int n;
    if (xic) {
        Status s;
        n = Xutf8LookupString(xic, k, buf, sizeof buf, &ks, &s);
        if (s == XBufferOverflow || s == XLookupNone || s == XLookupKeySym) n = 0;
    } else n = XLookupString(k, buf, sizeof buf, &ks, NULL);

    int sh = k->state & ShiftMask, ct = k->state & ControlMask, al = k->state & Mod1Mask;
    int mod = 1 + (sh ? 1 : 0) + (al ? 2 : 0) + (ct ? 4 : 0);

    if (ks == XK_Insert && sh) { paste(XA_PRIMARY); return; }
    if (sh && ct && (ks == XK_V || ks == XK_v)) { paste(a_clip); return; }
    if (sh && ct && (ks == XK_C || ks == XK_c)) { if (seltext) XSetSelectionOwner(dpy, a_clip, win, CurrentTime); return; }
    if (sh && !ct && !al && !alt && (ks == XK_Prior || ks == XK_Next)) {
        view_scroll(ks == XK_Prior ? (rows + 1) / 2 : -((rows + 1) / 2));
        return;
    }
    if (ct && !al && (ks == XK_equal || ks == XK_plus || ks == XK_KP_Add)) { zoom_font(1.0); return; }
    if (ct && !al && (ks == XK_minus || ks == XK_KP_Subtract)) { zoom_font(-1.0); return; }
    if (ct && !al && (ks == XK_0 || ks == XK_KP_0)) { zoom_font(0.0); return; }

    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
        if (keys[i].k != ks) continue;
        char t = keys[i].t;
        if (t == '~') {
            if (mod > 1) snprintf(out, sizeof out, "\033[%d;%d~", keys[i].n, mod);
            else snprintf(out, sizeof out, "\033[%d~", keys[i].n);
        } else if (mod > 1) snprintf(out, sizeof out, "\033[1;%d%c", mod, t);
        else if ((t >= 'P' && t <= 'S') || appcur) snprintf(out, sizeof out, "\033O%c", t);
        else snprintf(out, sizeof out, "\033[%c", t);
        kput(out, (int)strlen(out));
        return;
    }
    if (ks == XK_BackSpace) { kput(al ? "\033\177" : "\177", al ? 2 : 1); return; }
    if (ks == XK_ISO_Left_Tab) { kput("\033[Z", 3); return; }
    if (n > 0) {
        if (al) kput("\033", 1);
        kput(buf, n);
    }
}

/* ───────────────────────────── main ───────────────────────────── */

static long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000L + t.tv_nsec / 1000000L;
}

static void cell_at(int px, int py, int *x, int *y) {
    *x = clampi((px - cfg.pad) / cw, 0, cols - 1);
    *y = clampi((py - cfg.pad) / chh, 0, rows - 1);
}

int main(int argc, char **argv) {
    char **cmd = NULL;
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "-e") && i + 1 < argc) { cmd = &argv[i + 1]; break; }

    setlocale(LC_CTYPE, "");
    init_palette();
    load_config();

    hmax = cfg.scrollback;
    if (hmax > 0) {
        hist = calloc((size_t)hmax, sizeof *hist);
        hlen = calloc((size_t)hmax, sizeof *hlen);
        if (!hist || !hlen) hmax = 0;
    }

    if (!(dpy = XOpenDisplay(NULL))) { fprintf(stderr, "rterm: cannot open display\n"); return 1; }
    int scrn = DefaultScreen(dpy);
    XVisualInfo vinfo;
    if (XMatchVisualInfo(dpy, scrn, 32, TrueColor, &vinfo)) {
        vis = vinfo.visual;
        depth = 32;
        cmap = XCreateColormap(dpy, RootWindow(dpy, scrn), vis, AllocNone);
    } else {
        vis = DefaultVisual(dpy, scrn);
        cmap = DefaultColormap(dpy, scrn);
        depth = DefaultDepth(dpy, scrn);
    }

    load_fonts(scrn, 0.0);
    if (!font) { fprintf(stderr, "rterm: font not found\n"); return 1; }

    /* window size: in characters if set in the config, otherwise in pixels */
    winw = cfg.cols > 0 ? cfg.cols * cw + 2 * cfg.pad : cfg.width;
    winh = cfg.rows > 0 ? cfg.rows * chh + 2 * cfg.pad : cfg.height;
    cols = clampi((winw - 2 * cfg.pad) / cw, 1, 10000);
    rows = clampi((winh - 2 * cfg.pad) / chh, 1, 10000);

    XftColor bgc;
    getcol_a(cfg.bg, bg_alpha(), &bgc);
    XSetWindowAttributes wattr = {
        .background_pixel = bgc.pixel,
        .border_pixel = 0,
        .colormap = cmap,
    };
    win = XCreateWindow(dpy, RootWindow(dpy, scrn), 0, 0, winw, winh, 0,
                        depth, InputOutput, vis,
                        CWBackPixel | CWBorderPixel | CWColormap, &wattr);
    gc = XCreateGC(dpy, win, 0, NULL);
    newpix();

    XSizeHints *sh = XAllocSizeHints();
    sh->flags = PSize;
    sh->width = winw; sh->height = winh;
    fill_size_hints(sh);
    XClassHint ch = {"rterm", "Rterm"};
    Xutf8SetWMProperties(dpy, win, cfg.title, cfg.title, NULL, 0, sh, NULL, &ch);
    XFree(sh);

    a_utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    a_clip = XInternAtom(dpy, "CLIPBOARD", False);
    a_targets = XInternAtom(dpy, "TARGETS", False);
    a_paste = XInternAtom(dpy, "RTERM_PASTE", False);
    a_wmdel = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &a_wmdel, 1);

    XSetLocaleModifiers("");
    if ((xim = XOpenIM(dpy, NULL, NULL, NULL)))
        xic = XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                        XNClientWindow, win, XNFocusWindow, win, NULL);

    XSelectInput(dpy, win, ExposureMask | KeyPressMask | StructureNotifyMask | ButtonPressMask |
                           ButtonReleaseMask | ButtonMotionMask | FocusChangeMask);

    main_buf = mkbuf(cols, rows);
    alt_buf = mkbuf(cols, rows);
    scr = main_buf;
    top = 0; bot = rows - 1;

    /* start the shell in a pty */
    struct winsize ws = {rows, cols, winw, winh};
    pid_t pid = forkpty(&pty, NULL, NULL, &ws);
    if (pid < 0) { perror("forkpty"); return 1; }
    if (pid == 0) {
        setenv("TERM", "xterm-256color", 1);
        setenv("COLORTERM", "truecolor", 1);
        char wid[32];
        snprintf(wid, sizeof wid, "%lu", (unsigned long)win);
        setenv("WINDOWID", wid, 1);
        if (cmd) execvp(cmd[0], cmd);
        else {
            const char *sh2 = cfg.shell[0] ? cfg.shell : getenv("SHELL");
            if (!sh2 || !*sh2) sh2 = "/bin/sh";
            execlp(sh2, sh2, (char *)NULL);
        }
        perror("rterm: failed to start program"); /* visible in the terminal window */
        sleep(5);
        _exit(127);
    }

    draw(); /* first frame: the pixmap must not contain garbage on Expose */
    XMapWindow(dpy, win);

    int xfd = ConnectionNumber(dpy);
    long last = now_ms();
    unsigned char rb[16384];

    for (;;) {
        while (XPending(dpy)) {
            XEvent e;
            XNextEvent(dpy, &e);
            if (XFilterEvent(&e, None)) continue;
            switch (e.type) {
            case KeyPress: key(&e.xkey); break;
            case Expose: if (e.xexpose.count == 0) XCopyArea(dpy, pix, win, gc, 0, 0, winw, winh, 0, 0); break;
            case ConfigureNotify:
                if (e.xconfigure.width != winw || e.xconfigure.height != winh) {
                    winw = e.xconfigure.width; winh = e.xconfigure.height;
                    newpix();
                    resize((winw - 2 * cfg.pad) / cw, (winh - 2 * cfg.pad) / chh);
                    dirty = 1;
                }
                break;
            case FocusIn: focused = 1; dirty = 1; if (xic) XSetICFocus(xic); break;
            case FocusOut: focused = 0; dirty = 1; if (xic) XUnsetICFocus(xic); break;
            case ButtonPress:
                if (e.xbutton.button == Button1) {
                    cell_at(e.xbutton.x, e.xbutton.y, &sax, &say);
                    sbx = sax; sby = say;
                    sel_drag = 1;
                    if (sel_on) { sel_on = 0; dirty = 1; }
                } else if (e.xbutton.button == Button2) paste(XA_PRIMARY);
                else if (e.xbutton.button == Button4 || e.xbutton.button == Button5) {
                    int up = e.xbutton.button == Button4;
                    if (alt) { /* on the alternate screen the wheel sends arrows */
                        char s[8];
                        snprintf(s, sizeof s, appcur ? "\033O%c" : "\033[%c", up ? 'A' : 'B');
                        for (int i = 0; i < 3; i++) ptywrite(s, (int)strlen(s));
                    } else view_scroll(up ? 3 : -3);
                }
                break;
            case MotionNotify:
                if (sel_drag) {
                    cell_at(e.xmotion.x, e.xmotion.y, &sbx, &sby);
                    sel_on = (sax != sbx || say != sby);
                    dirty = 1;
                }
                break;
            case ButtonRelease:
                if (e.xbutton.button == Button1) { sel_drag = 0; if (sel_on) sel_copy(); }
                break;
            case SelectionNotify: on_selection_notify(&e.xselection); break;
            case SelectionRequest: on_selection_request(&e.xselectionrequest); break;
            case SelectionClear: sel_on = 0; dirty = 1; break;
            case ClientMessage:
                if ((Atom)e.xclient.data.l[0] == a_wmdel) goto done;
                break;
            }
        }

        struct timeval tv, *tp = NULL;
        if (dirty) {
            long el = now_ms() - last;
            if (el >= FRAME_MS) { draw(); dirty = 0; last = now_ms(); }
            else { tv.tv_sec = 0; tv.tv_usec = (FRAME_MS - el) * 1000; tp = &tv; }
        }

        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(xfd, &fds);
        FD_SET(pty, &fds);
        if (select((xfd > pty ? xfd : pty) + 1, &fds, NULL, NULL, tp) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (FD_ISSET(pty, &fds)) {
            ssize_t n = read(pty, rb, sizeof rb);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break; /* the shell has exited */
            for (ssize_t i = 0; i < n; i++) feed(rb[i]);
            if (!sel_drag) sel_on = 0;
            dirty = 1;
        }
    }
done:
    close(pty);
    return 0;
}
