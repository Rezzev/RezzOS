/*
 * Интерактивный мини-top для Linux.
 * Сборка: gcc -O2 -Wall -Wextra -o top top.c
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <string.h>
#include <strings.h>
#include <signal.h>
#include <termios.h>
#include <time.h>
#include <errno.h>
#include <poll.h>
#include <pwd.h>
#include <ctype.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/resource.h>

#define MAX_CMD_LEN 256
#define OB_SIZE     (256 * 1024)
#define REFRESH_MS  1000

/* ------------------------------------------------------------------ */
/* Типы и глобальное состояние                                         */
/* ------------------------------------------------------------------ */

typedef struct {
    int pid, uid;
    char state;
    long prio, nice, threads;
    unsigned long long ticks, starttime, rss_kb;
    double cpu, mem;
    char cmd[MAX_CMD_LEN];
} proc_t;

enum { SORT_CPU, SORT_MEM, SORT_PID, SORT_NAME };
enum { M_NORMAL, M_FILTER, M_SIGNAL, M_CONFIRM, M_HELP };
enum { K_NONE = -1, K_ESC = 27, K_ENTER = 10, K_BS = 127,
       K_UP = 1000, K_DOWN, K_RIGHT, K_LEFT, K_PGUP, K_PGDN, K_HOME, K_END, K_DEL };

static proc_t *procs, *prev;      /* оба отсортированы по pid после sample() */
static int proc_count, prev_count, cap;
static int *view, view_count;     /* индексы в procs: фильтр + сортировка */

static unsigned long long prev_sys_ticks, prev_idle_ticks;
static unsigned long long mem_total_kb;
static double cpu_total, mem_pct;
static char mem_txt[48];
static long page_size = 4096, num_cpus = 1;

static int sort_key = SORT_CPU, sort_rev = 0;
static int only_mine = 0, paused = 0;
static int mode = M_NORMAL;
static int sel_idx = 0, sel_pid = 0, scroll_top = 0;
static char filter[64]; static int flen;
static char sigbuf[16]; static int siglen;
static int pending_sig;
static char msg[160]; static long long msg_until;

static volatile sig_atomic_t running = 1, term_resized = 1;
static int term_rows = 24, term_cols = 80;
static struct termios orig_termios;
static int raw_enabled = 0;

static struct { char buf[OB_SIZE]; size_t len; } ob;

/* ------------------------------------------------------------------ */
/* Утилиты                                                             */
/* ------------------------------------------------------------------ */

static long long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static long long fast_atoll(const char **s) {
    long long res = 0;
    while (**s == ' ') (*s)++;
    while (**s >= '0' && **s <= '9') { res = res * 10 + (**s - '0'); (*s)++; }
    return res;
}

static int read_file(const char *path, char *buf, size_t size) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buf, size - 1);
    close(fd);
    if (n < 0) n = 0;
    buf[n] = '\0';
    return (int)n;
}

static void write_all(const char *s, size_t n) {
    while (n > 0) {
        ssize_t w = write(STDOUT_FILENO, s, n);
        if (w < 0) { if (errno == EINTR) continue; return; }
        s += w; n -= (size_t)w;
    }
}

static void set_msg(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    msg_until = now_ms() + 3500;
}

static void buf_appends(const char *s) {
    size_t l = strlen(s);
    if (ob.len + l < sizeof ob.buf) { memcpy(ob.buf + ob.len, s, l); ob.len += l; }
}

static void buf_printf(const char *fmt, ...) {
    if (ob.len >= sizeof ob.buf) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(ob.buf + ob.len, sizeof ob.buf - ob.len, fmt, ap);
    va_end(ap);
    if (n > 0) {
        ob.len += (size_t)n;
        if (ob.len > sizeof ob.buf) ob.len = sizeof ob.buf;
    }
}

static void fmt_kb(unsigned long long kb, char *out, size_t n) {
    if (kb < 1024)            snprintf(out, n, "%lluK", kb);
    else if (kb < 1024 * 1024) snprintf(out, n, "%lluM", kb / 1024);
    else                      snprintf(out, n, "%.1fG", kb / 1048576.0);
}

static const char *uid_name(int uid) {
    static struct { int uid; char name[16]; } cache[64];
    static int n;
    static char fallback[16];
    for (int i = 0; i < n; i++) if (cache[i].uid == uid) return cache[i].name;
    struct passwd *pw = getpwuid((uid_t)uid);
    char tmp[16];
    if (pw) snprintf(tmp, sizeof tmp, "%s", pw->pw_name);
    else    snprintf(tmp, sizeof tmp, "%d", uid);
    if (n < 64) {
        cache[n].uid = uid;
        snprintf(cache[n].name, sizeof cache[n].name, "%s", tmp);
        return cache[n++].name;
    }
    snprintf(fallback, sizeof fallback, "%s", tmp);
    return fallback;
}

/* ------------------------------------------------------------------ */
/* Сигналы                                                             */
/* ------------------------------------------------------------------ */

static const struct { const char *name; int num; } sigtab[] = {
    {"HUP", SIGHUP}, {"INT", SIGINT}, {"QUIT", SIGQUIT}, {"KILL", SIGKILL},
    {"USR1", SIGUSR1}, {"USR2", SIGUSR2}, {"TERM", SIGTERM},
    {"CONT", SIGCONT}, {"STOP", SIGSTOP}, {"TSTP", SIGTSTP},
};

static const char *sig_name(int s) {
    for (size_t i = 0; i < sizeof sigtab / sizeof *sigtab; i++)
        if (sigtab[i].num == s) return sigtab[i].name;
    return "?";
}

static int parse_signal(const char *s) {
    if (!*s) return SIGTERM;
    int all_digits = 1;
    for (const char *p = s; *p; p++) if (!isdigit((unsigned char)*p)) all_digits = 0;
    if (all_digits) { int n = atoi(s); return (n > 0 && n < 65) ? n : -1; }
    if (strncasecmp(s, "SIG", 3) == 0) s += 3;
    for (size_t i = 0; i < sizeof sigtab / sizeof *sigtab; i++)
        if (strcasecmp(s, sigtab[i].name) == 0) return sigtab[i].num;
    return -1;
}

/* ------------------------------------------------------------------ */
/* Сбор данных                                                         */
/* ------------------------------------------------------------------ */

static void ensure_cap(int n) {
    if (n <= cap) return;
    int nc = cap ? cap : 512;
    while (nc < n) nc *= 2;
    procs = realloc(procs, (size_t)nc * sizeof *procs);
    prev  = realloc(prev,  (size_t)nc * sizeof *prev);
    view  = realloc(view,  (size_t)nc * sizeof *view);
    if (!procs || !prev || !view) { perror("realloc"); exit(1); }
    cap = nc;
}

static int cmp_pid(const void *a, const void *b) {
    return ((const proc_t *)a)->pid - ((const proc_t *)b)->pid;
}

static double get_global_cpu_pct(unsigned long long *out_delta) {
    char buf[512];
    *out_delta = 0;
    if (read_file("/proc/stat", buf, sizeof buf) > 0 && strncmp(buf, "cpu ", 4) == 0) {
        const char *p = buf + 4;
        unsigned long long user = fast_atoll(&p), nice = fast_atoll(&p),
            sys = fast_atoll(&p), idle = fast_atoll(&p), iow = fast_atoll(&p),
            irq = fast_atoll(&p), sirq = fast_atoll(&p), steal = fast_atoll(&p);
        unsigned long long tidle = idle + iow;
        unsigned long long total = user + nice + sys + irq + sirq + steal + tidle;
        unsigned long long d = total - prev_sys_ticks;
        unsigned long long di = tidle - prev_idle_ticks;
        prev_sys_ticks = total; prev_idle_ticks = tidle;
        *out_delta = d;
        if (d == 0 || di > d) return 0.0;
        return (double)(d - di) * 100.0 / (double)d;
    }
    return 0.0;
}

static double get_mem_pct(void) {
    char buf[4096];
    unsigned long long total = 0, avail = 0, freem = 0, bufs = 0, cache = 0;
    int have_avail = 0;
    if (read_file("/proc/meminfo", buf, sizeof buf) > 0) {
        const char *p = buf;
        while (p && *p) {
            if      (!strncmp(p, "MemTotal:", 9))     { p += 9;  total = (unsigned long long)fast_atoll(&p); }
            else if (!strncmp(p, "MemAvailable:", 13)) { p += 13; avail = (unsigned long long)fast_atoll(&p); have_avail = 1; }
            else if (!strncmp(p, "MemFree:", 8))      { p += 8;  freem = (unsigned long long)fast_atoll(&p); }
            else if (!strncmp(p, "Buffers:", 8))      { p += 8;  bufs = (unsigned long long)fast_atoll(&p); }
            else if (!strncmp(p, "Cached:", 7))       { p += 7;  cache = (unsigned long long)fast_atoll(&p); }
            p = strchr(p, '\n');
            if (p) p++;
        }
    }
    mem_total_kb = total;
    if (!total) return 0.0;
    unsigned long long used;
    if (have_avail) used = total > avail ? total - avail : 0;
    else { unsigned long long r = freem + bufs + cache; used = total > r ? total - r : 0; }
    char a[16], b[16];
    fmt_kb(used, a, sizeof a); fmt_kb(total, b, sizeof b);
    snprintf(mem_txt, sizeof mem_txt, "%s/%s", a, b);
    return 100.0 * (double)used / (double)total;
}

static void sample(void) {
    DIR *dir = opendir("/proc");
    if (!dir) return;

    unsigned long long sys_delta = 0;
    cpu_total = get_global_cpu_pct(&sys_delta);
    mem_pct = get_mem_pct();

    proc_t *t = prev; prev = procs; procs = t;
    prev_count = proc_count; proc_count = 0;

    struct dirent *ent;
    char path[64], buf[4096], cbuf[4096];

    while ((ent = readdir(dir)) != NULL) {
        const char *s = ent->d_name;
        if (*s < '1' || *s > '9') continue;
        int ok = 1;
        for (const char *q = s; *q; q++) if (*q < '0' || *q > '9') { ok = 0; break; }
        if (!ok) continue;
        int pid = atoi(s);

        snprintf(path, sizeof path, "/proc/%d/stat", pid);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        struct stat st;
        if (fstat(fd, &st) < 0) { close(fd); continue; }
        ssize_t n = read(fd, buf, sizeof buf - 1);
        close(fd);
        if (n <= 0) continue;
        buf[n] = '\0';

        char *p1 = strchr(buf, '('), *p2 = strrchr(buf, ')');
        if (!p1 || !p2 || p2 < p1) continue;

        char comm[64];
        int len = (int)(p2 - p1 - 1);
        if (len > 63) len = 63;
        memcpy(comm, p1 + 1, (size_t)len);
        comm[len] = '\0';

        /* поля после ")": f[0] = state (поле №3), f[k] = поле №(k+3) */
        char *f[24], *save;
        int nf = 0;
        for (char *tok = strtok_r(p2 + 2, " ", &save); tok && nf < 22;
             tok = strtok_r(NULL, " ", &save))
            f[nf++] = tok;
        if (nf < 22) continue;

        ensure_cap(proc_count + 1);
        proc_t *p = &procs[proc_count];
        memset(p, 0, sizeof *p);
        p->pid = pid;
        p->uid = (int)st.st_uid;
        p->state = f[0][0];
        p->ticks = strtoull(f[11], NULL, 10) + strtoull(f[12], NULL, 10); /* utime+stime */
        p->prio = strtol(f[15], NULL, 10);
        p->nice = strtol(f[16], NULL, 10);
        p->threads = strtol(f[17], NULL, 10);
        p->starttime = strtoull(f[19], NULL, 10);
        p->rss_kb = strtoull(f[21], NULL, 10) * (unsigned long long)page_size / 1024;
        if (mem_total_kb) p->mem = 100.0 * (double)p->rss_kb / (double)mem_total_kb;

        proc_t key = { .pid = pid };
        proc_t *pp = prev_count ? bsearch(&key, prev, (size_t)prev_count, sizeof *prev, cmp_pid) : NULL;
        if (pp && pp->starttime == p->starttime) {
            memcpy(p->cmd, pp->cmd, sizeof p->cmd);
            if (sys_delta > 0 && p->ticks >= pp->ticks)
                p->cpu = 100.0 * (double)num_cpus * (double)(p->ticks - pp->ticks) / (double)sys_delta;
        } else {
            snprintf(path, sizeof path, "/proc/%d/cmdline", pid);
            int cl = read_file(path, cbuf, sizeof cbuf);
            while (cl > 0 && cbuf[cl - 1] == '\0') cl--;
            for (int i = 0; i < cl; i++) if (cbuf[i] == '\0') cbuf[i] = ' ';
            cbuf[cl] = '\0';
            if (cl > 0) snprintf(p->cmd, sizeof p->cmd, "%s", cbuf);
            else        snprintf(p->cmd, sizeof p->cmd, "[%s]", comm);
        }
        proc_count++;
    }
    closedir(dir);
    qsort(procs, (size_t)proc_count, sizeof *procs, cmp_pid);
}

/* ------------------------------------------------------------------ */
/* Представление: фильтр, сортировка, выбор                            */
/* ------------------------------------------------------------------ */

static int cmp_view(const void *a, const void *b) {
    const proc_t *pa = &procs[*(const int *)a], *pb = &procs[*(const int *)b];
    int r = 0;
    switch (sort_key) {
    case SORT_CPU:  r = (pa->cpu < pb->cpu) - (pa->cpu > pb->cpu); break;
    case SORT_MEM:  r = (pa->rss_kb < pb->rss_kb) - (pa->rss_kb > pb->rss_kb); break;
    case SORT_PID:  r = pa->pid - pb->pid; break;
    case SORT_NAME: r = strcasecmp(pa->cmd, pb->cmd); break;
    }
    if (sort_rev) r = -r;
    return r ? r : pa->pid - pb->pid;
}

static void build_view(void) {
    uid_t me = geteuid();
    char pidstr[16];
    view_count = 0;
    for (int i = 0; i < proc_count; i++) {
        proc_t *p = &procs[i];
        if (only_mine && (uid_t)p->uid != me) continue;
        if (filter[0]) {
            snprintf(pidstr, sizeof pidstr, "%d", p->pid);
            if (!strcasestr(p->cmd, filter) && !strstr(pidstr, filter) &&
                !strcasestr(uid_name(p->uid), filter)) continue;
        }
        view[view_count++] = i;
    }
    qsort(view, (size_t)view_count, sizeof *view, cmp_view);

    int found = -1;
    for (int i = 0; i < view_count; i++)
        if (procs[view[i]].pid == sel_pid) { found = i; break; }
    if (found >= 0) sel_idx = found;
    else {
        if (sel_idx >= view_count) sel_idx = view_count - 1;
        if (sel_idx < 0) sel_idx = 0;
        sel_pid = view_count ? procs[view[sel_idx]].pid : 0;
    }
}

static proc_t *selected(void) {
    return view_count ? &procs[view[sel_idx]] : NULL;
}

static void move_sel(int d) {
    if (!view_count) return;
    long v = (long)sel_idx + d;
    if (v < 0) v = 0;
    if (v >= view_count) v = view_count - 1;
    sel_idx = (int)v;
    sel_pid = procs[view[sel_idx]].pid;
}

static void set_sort(int key) {
    if (sort_key == key) sort_rev = !sort_rev;
    else { sort_key = key; sort_rev = 0; }
    build_view();
}

/* ------------------------------------------------------------------ */
/* Действия над процессом                                              */
/* ------------------------------------------------------------------ */

static void do_signal(int sig) {
    proc_t *p = selected();
    if (!p) { set_msg("Нет выбранного процесса"); return; }
    if (kill(p->pid, sig) == 0) {
        set_msg("SIG%s (%d) -> PID %d", sig_name(sig), sig, p->pid);
        if (sig == SIGSTOP || sig == SIGTSTP) p->state = 'T';
        else if (sig == SIGCONT) p->state = 'R';
    } else {
        set_msg("kill %d: %s", p->pid, strerror(errno));
    }
}

static void toggle_stop(void) {
    proc_t *p = selected();
    if (!p) return;
    do_signal((p->state == 'T' || p->state == 't') ? SIGCONT : SIGSTOP);
}

static void renice(int d) {
    proc_t *p = selected();
    if (!p) return;
    int nn = (int)p->nice + d;
    if (nn < -20) nn = -20;
    if (nn > 19) nn = 19;
    if (setpriority(PRIO_PROCESS, (id_t)p->pid, nn) == 0) {
        p->nice = nn;
        set_msg("PID %d: nice = %d", p->pid, nn);
    } else {
        set_msg("renice %d: %s", p->pid, strerror(errno));
    }
}

/* ------------------------------------------------------------------ */
/* Ввод                                                                */
/* ------------------------------------------------------------------ */

static int read_byte(int timeout_ms) {
    struct pollfd pfd = { STDIN_FILENO, POLLIN, 0 };
    if (poll(&pfd, 1, timeout_ms) <= 0) return -1;
    unsigned char c;
    return read(STDIN_FILENO, &c, 1) == 1 ? c : -1;
}

static int read_key(void) {
    int c = read_byte(0);
    if (c < 0) return K_NONE;
    if (c == 13) return K_ENTER;
    if (c == 8) return K_BS;
    if (c != 27) return c;

    int c2 = read_byte(25);
    if (c2 != '[' && c2 != 'O') return K_ESC;
    int num = 0, c3 = read_byte(25);
    while (c3 == ';' || (c3 >= '0' && c3 <= '9')) {
        num = (c3 == ';') ? 0 : num * 10 + (c3 - '0');
        c3 = read_byte(25);
    }
    switch (c3) {
    case 'A': return K_UP;
    case 'B': return K_DOWN;
    case 'C': return K_RIGHT;
    case 'D': return K_LEFT;
    case 'H': return K_HOME;
    case 'F': return K_END;
    case '~':
        switch (num) {
        case 1: case 7: return K_HOME;
        case 4: case 8: return K_END;
        case 5: return K_PGUP;
        case 6: return K_PGDN;
        case 3: return K_DEL;
        }
    }
    return K_NONE;
}

static int page_rows(void) {
    int r = term_rows - 5;
    return r < 1 ? 1 : r;
}

static void handle_key(int k) {
    switch (mode) {
    case M_HELP:
        mode = M_NORMAL;
        return;
    case M_FILTER:
        if (k == K_ESC)        { filter[0] = '\0'; flen = 0; mode = M_NORMAL; }
        else if (k == K_ENTER) { mode = M_NORMAL; }
        else if (k == K_BS)    { if (flen) filter[--flen] = '\0'; }
        else if (k >= 32 && k < 127 && flen < (int)sizeof filter - 1) {
            filter[flen++] = (char)k; filter[flen] = '\0';
        }
        build_view();
        return;
    case M_SIGNAL:
        if (k == K_ESC) mode = M_NORMAL;
        else if (k == K_ENTER) {
            int s = parse_signal(sigbuf);
            if (s < 0) set_msg("Неизвестный сигнал: %s", sigbuf);
            else do_signal(s);
            mode = M_NORMAL;
        }
        else if (k == K_BS) { if (siglen) sigbuf[--siglen] = '\0'; }
        else if (k < 128 && isalnum(k) && siglen < (int)sizeof sigbuf - 1) {
            sigbuf[siglen++] = (char)k; sigbuf[siglen] = '\0';
        }
        return;
    case M_CONFIRM:
        if (k == 'y' || k == 'Y') do_signal(pending_sig);
        mode = M_NORMAL;
        return;
    }

    switch (k) {
    case 'q': case 'Q': running = 0; break;
    case K_UP:   move_sel(-1); break;
    case K_DOWN: move_sel(1); break;
    case K_PGUP: move_sel(-page_rows()); break;
    case K_PGDN: move_sel(page_rows()); break;
    case K_HOME: move_sel(-view_count); break;
    case K_END:  move_sel(view_count); break;
    case 'k':
        if (selected()) { mode = M_SIGNAL; sigbuf[0] = '\0'; siglen = 0; }
        break;
    case 'K':
        if (selected()) { mode = M_CONFIRM; pending_sig = SIGKILL; }
        break;
    case 's': toggle_stop(); break;
    case '+': case '=': renice(1); break;
    case '-': renice(-1); break;
    case 'c': set_sort(SORT_CPU); break;
    case 'm': set_sort(SORT_MEM); break;
    case 'p': set_sort(SORT_PID); break;
    case 'n': set_sort(SORT_NAME); break;
    case 'r': sort_rev = !sort_rev; build_view(); break;
    case 'u': only_mine = !only_mine; build_view(); break;
    case '/': mode = M_FILTER; break;
    case ' ': paused = !paused; break;
    case 'h': case '?': mode = M_HELP; break;
    case K_ESC:
        if (filter[0]) { filter[0] = '\0'; flen = 0; build_view(); }
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Отрисовка                                                           */
/* ------------------------------------------------------------------ */

static void draw_bar(const char *lbl, double pct, const char *extra) {
    int extra_len = extra ? (int)strlen(extra) + 1 : 0;
    int bar_len = term_cols - 18 - extra_len;
    if (bar_len < 10) bar_len = 10;
    if (bar_len > 200) bar_len = 200;
    int filled = (int)(pct / 100.0 * bar_len);
    if (filled > bar_len) filled = bar_len;
    if (filled < 0) filled = 0;

    buf_printf("\033[1;36m%-4s\033[0m [\033[%sm", lbl,
               pct < 50 ? "32" : pct < 80 ? "33" : "31");
    for (int i = 0; i < bar_len; i++) buf_appends(i < filled ? "|" : " ");
    buf_printf("\033[0m] %5.1f%%", pct);
    if (extra) buf_printf(" %s", extra);
    buf_appends("\033[K\r\n");
}

static void put_line(const char *text, const char *sgr) {
    char line[1024];
    snprintf(line, sizeof line, "%s", text);
    if ((int)strlen(line) > term_cols) line[term_cols] = '\0';
    if (sgr) buf_printf("%s%s\033[K\033[0m", sgr, line);
    else     buf_printf("%s\033[K", line);
}

static void render_help(void) {
    static const char *lines[] = {
        "  Управление",
        "",
        "  Up/Down, PgUp/PgDn, Home/End   выбор процесса",
        "  k          отправить сигнал (номер или имя: 9, KILL, SIGHUP; Enter = TERM)",
        "  K          SIGKILL (с подтверждением)",
        "  s          остановить / продолжить процесс (SIGSTOP / SIGCONT)",
        "  + / -      изменить nice (повторный - требует root)",
        "",
        "  c m p n    сортировка: CPU, MEM, PID, имя (повторное нажатие - реверс)",
        "  r          реверс сортировки",
        "  /          фильтр по имени, PID или пользователю (Esc - сброс)",
        "  u          только процессы текущего пользователя",
        "  Space      пауза обновления",
        "  q          выход",
        "",
        "  Нажмите любую клавишу...",
    };
    buf_appends("\033[H");
    for (size_t i = 0; i < sizeof lines / sizeof *lines; i++) {
        put_line(lines[i], i == 0 ? "\033[7m" : NULL);
        buf_appends("\r\n");
    }
    buf_appends("\033[J");
}

static void render(void) {
    ob.len = 0;
    if (mode == M_HELP) { render_help(); write_all(ob.buf, ob.len); return; }

    buf_appends("\033[H");
    draw_bar("CPU", cpu_total, NULL);
    draw_bar("MEM", mem_pct, mem_txt);

    char line[1024];
    int natural_desc = (sort_key == SORT_CPU || sort_key == SORT_MEM);
    const char *sn = sort_key == SORT_CPU ? "CPU" : sort_key == SORT_MEM ? "MEM" :
                     sort_key == SORT_PID ? "PID" : "NAME";
    snprintf(line, sizeof line, "Tasks: %d  Shown: %d  Sort: %s %s%s%s%s%s",
             proc_count, view_count, sn, (natural_desc != sort_rev) ? "desc" : "asc",
             filter[0] ? "  Filter: " : "", filter,
             only_mine ? "  [mine]" : "", paused ? "  [PAUSED]" : "");
    put_line(line, NULL);
    buf_appends("\r\n");

    put_line("    PID USER      PRI  NI S THR  CPU%  MEM%   RES COMMAND", "\033[7m");
    buf_appends("\r\n");

    int rows = page_rows();
    if (sel_idx < scroll_top) scroll_top = sel_idx;
    if (sel_idx >= scroll_top + rows) scroll_top = sel_idx - rows + 1;
    if (scroll_top > view_count - rows) scroll_top = view_count - rows;
    if (scroll_top < 0) scroll_top = 0;

    for (int r = 0; r < rows; r++) {
        int i = scroll_top + r;
        if (i < view_count) {
            proc_t *p = &procs[view[i]];
            char res[16];
            fmt_kb(p->rss_kb, res, sizeof res);
            snprintf(line, sizeof line, "%7d %-9.9s %3ld %3ld %c %3ld %5.1f %5.1f %5s %s",
                     p->pid, uid_name(p->uid), p->prio, p->nice, p->state, p->threads,
                     p->cpu, p->mem, res, p->cmd);
            put_line(line, i == sel_idx ? "\033[30;46m" : NULL);
        } else {
            buf_appends("\033[K");
        }
        buf_appends("\r\n");
    }

    buf_printf("\033[%d;1H", term_rows);
    proc_t *sp = selected();
    if (mode == M_FILTER) {
        snprintf(line, sizeof line, "Фильтр: %s_   (Enter - применить, Esc - сбросить)", filter);
        put_line(line, "\033[1;33m");
    } else if (mode == M_SIGNAL && sp) {
        snprintf(line, sizeof line,
                 "Сигнал для PID %d: [%s]_   (HUP 1, INT 2, KILL 9, TERM 15, CONT 18, STOP 19; Enter = TERM, Esc)",
                 sp->pid, sigbuf);
        put_line(line, "\033[1;33m");
    } else if (mode == M_CONFIRM && sp) {
        snprintf(line, sizeof line, "Отправить SIG%s процессу %d (%s)? [y/N]",
                 sig_name(pending_sig), sp->pid, sp->cmd);
        put_line(line, "\033[1;31m");
    } else if (msg[0] && now_ms() < msg_until) {
        put_line(msg, "\033[1;32m");
    } else {
        put_line("q Выход  Up/Dn Выбор  k Сигнал  K Kill  s Stop/Cont  +/- Nice  "
                 "c/m/p/n Сортировка  / Фильтр  u Мои  h Помощь", "\033[7m");
    }
    write_all(ob.buf, ob.len);
}

/* ------------------------------------------------------------------ */
/* Терминал и main                                                     */
/* ------------------------------------------------------------------ */

static void restore_term(void) {
    if (!raw_enabled) return;
    raw_enabled = 0;
    write_all("\033[0m\033[?25h\033[?1049l", 19);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}

static void handle_sig(int sig) {
    if (sig == SIGWINCH) term_resized = 1;
    else running = 0;
}

int main(void) {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "top: нужен интерактивный терминал\n");
        return 1;
    }
    page_size = sysconf(_SC_PAGESIZE);
    num_cpus = sysconf(_SC_NPROCESSORS_ONLN);
    if (num_cpus < 1) num_cpus = 1;

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = handle_sig;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGWINCH, &sa, NULL);

    tcgetattr(STDIN_FILENO, &orig_termios);
    struct termios raw = orig_termios;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    raw_enabled = 1;
    atexit(restore_term);
    write_all("\033[?1049h\033[?25l", 14);

    sample();
    build_view();
    long long next = now_ms() + 300;   /* первое обновление быстрее, чтобы сразу появился CPU% */

    while (running) {
        if (term_resized) {
            struct winsize ws;
            if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row && ws.ws_col) {
                term_rows = ws.ws_row;
                term_cols = ws.ws_col;
            }
            term_resized = 0;
        }
        render();

        int wait = paused ? 500 : (int)(next - now_ms());
        if (wait < 0) wait = 0;
        if (wait > 500) wait = 500;
        struct pollfd pfd = { STDIN_FILENO, POLLIN, 0 };
        poll(&pfd, 1, wait);

        int k;
        while (running && (k = read_key()) != K_NONE) handle_key(k);

        if (!paused && now_ms() >= next) {
            sample();
            build_view();
            next = now_ms() + REFRESH_MS;
        }
    }
    return 0;
}
