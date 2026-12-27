// The window of `std.win`. It comes behind sys.c, and only when a program uses it. Every
// system has these two:
//     win_open(w, h, scale, title)   opens it, and gives null, or why there is none
//     win_show(pixels, seconds)      shows them, waits for so long and takes what happened
//                                    since the last time. Gives x | y << 16 | wheel << 32,
//                                    or -1 without a window. Less than 0 seconds close it
// Here is the one for X11, which also shows it on Wayland and on macOS with XQuartz. It
// speaks to the server by its socket, so it needs no library.

// ---- Keys, on every system ----

// Of each key 1 while it is down, and 2 if that is new. Number 0 is no key, and never down.
static u8 win_keys[256];
// The names by their numbers: buttons of the mouse, and then the keys in the order in which
// Linux and the keyboards themselves count them, from 1 on. Those without a name are left out.
#define WIN_KEYS 3
static const char win_names[] =
    "mouse1\nmouse2\nmouse3\n"
    "escape\n1\n2\n3\n4\n5\n6\n7\n8\n9\n0\n-\n=\nbackspace\ntab\nq\nw\ne\nr\nt\ny\nu\ni\no\np\n[\n]\nenter\nlctrl\n"
    "a\ns\nd\nf\ng\nh\nj\nk\nl\n;\n'\n`\nlshift\n\\\nz\nx\nc\nv\nb\nn\nm\n,\n.\n/\nrshift\n\nlalt\nspace\ncaps_lock\n"
    "f1\nf2\nf3\nf4\nf5\nf6\nf7\nf8\nf9\nf10\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\nf11\nf12\n\n\n\n\n\n\n\n\nrctrl\n\n\nralt\n\n"
    "home\nup\npage_up\nleft\nright\nend\ndown\npage_down\ninsert\ndelete\n";
// The number of a name, or 0.
UNUSED static int win_code(const u8 *name, i64 len) {
    int n = 1;
    for (const char *p = win_names, *q; *p; p = q + 1, n++) {
        for (q = p; *q != '\n';) q++;
        if (len && q - p == len && !memcmp(p, name, len)) return n;
    }
    return 0;
}
// Whether one of these bits is set for a key.
UNUSED static i64 win_key(O5 *c, void *name, i64 bits) { (void)c; O5Str *s = name; return (win_keys[win_code(s->b, s->n)] & bits) != 0; }

// ---- For the terminal, which std/win.o5s does on its own ----

// The number of the key with this sign.
UNUSED static i64 win_char(O5 *c, i64 sign) { (void)c; u8 b = sign; return win_code(&b, 1); }
UNUSED static void win_press(O5 *c, i64 n, i64 bits) { (void)c; if (n > 0 && n < 256) win_keys[n] = bits; }
// Writes a list of bytes at once, which takes no memory from frame to frame.
UNUSED static void win_put(O5 *c, void *text) {
    O5List *l = text;
    const u8 *p = l->d;
    o5_flush(c);
    for (i64 n = l->n, r; n; p += r, n -= r) {
        while ((r = write(1, p, n)) < 0 && errno == EINTR);
        if (r <= 0) return;
    }
}
// Waits, and lets the sound go on meanwhile.
UNUSED static void win_wait(O5 *c, double seconds) {
    if (o5_each_frame) o5_each_frame(c);
    sys_sleep(c, seconds);
}

#if defined _WIN32 || defined __wasi__
UNUSED static void *win_open(O5 *c, i64 w, i64 h, i64 scale, void *title) {
    (void)w; (void)h; (void)scale; (void)title;
    return sys_text(c, "this system has none yet");
}
UNUSED static i64 win_show(O5 *c, void *pixels, double seconds) { (void)c; (void)pixels; (void)seconds; return -1; }
#else

// ---- X11 ----

#ifndef O5_BARE
#include <sys/un.h>
#endif

static struct {
    int on, fd, w, h, scale;
    // Our first number for things of the server: the window. The one behind it says how to
    // paint, and then comes the picture.
    uint32_t id;
    // What the server calls the wish to close the window.
    uint32_t gone;
    // The key that went up last, and when.
    uint32_t up, up_time;
    int x, y;
} W;
// One request, or what comes first from the server: 65535 words, and two more.
static uint32_t win_buf[65538];

static void win_close(void) {
    if (W.on) close(W.fd);
    W.on = 0;
}
// When the server is gone, so is the window.
static void win_send(const void *p, i64 n) {
    for (i64 r; W.on && n; p = (const u8 *)p + r, n -= r) {
        while ((r = send(W.fd, p, n, MSG_NOSIGNAL)) < 0 && errno == EINTR);
        if (r <= 0) { win_close(); return; }
    }
}
static void win_get(void *to, i64 n) {
    for (i64 r; W.on && n; to = (u8 *)to + r, n -= r) {
        while ((r = read(W.fd, to, n)) < 0 && errno == EINTR);
        if (r <= 0) { win_close(); return; }
    }
}
// A request has its number, a detail and its length in words in front.
#define WIN_ASK(...) do { uint32_t r_[] = {__VA_ARGS__}; r_[0] |= sizeof r_ / 4 << 16; win_send(r_, sizeof r_); } while (0)
// The same with a text or numbers behind it: `size` bytes.
static void win_tell(const uint32_t *head, int words, const void *p, uint32_t size) {
    memcpy(win_buf, head, words * 4);
    memcpy(win_buf + words, p, size);
    words += (size + 3) / 4;
    win_buf[0] |= words << 16;
    win_send(win_buf, words * 4);
}
// The number that the server has for a name.
static uint32_t win_atom(const char *name) {
    uint32_t n = strlen(name), r[8] = {16, n};
    win_tell(r, 2, name, n);
    win_get(r, 32);
    return r[2];
}
// Says something about the window: `n` values of 8 or 32 bits.
static void win_note(uint32_t what, uint32_t type, uint32_t bits, const void *p, uint32_t n) {
    win_tell((uint32_t[]){18, W.id, what, type, bits, n}, 6, p, n * bits / 8);
}

// Asks the server to let us in, with a key of 16 bytes or without one. Its answer is in
// `win_buf`, also when that is no.
static int win_greet(const struct sockaddr_un *to, const u8 *key) {
    struct { u8 order, pad; uint16_t major, minor, kind, size, end; char name[20]; u8 key[16]; } hi = {'l', 0, 11, 0, 0, 0, 0, "MIT-MAGIC-COOKIE-1"};
#ifdef SOCK_CLOEXEC
    W.fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
#else
    W.fd = socket(AF_UNIX, SOCK_STREAM, 0);
    fcntl(W.fd, F_SETFD, FD_CLOEXEC);
#endif
    if (W.fd < 0) return 0;
    W.on = 1;
    win_buf[0] = 0;
    if (connect(W.fd, (const void *)to, sizeof *to)) { win_close(); return 0; }
#ifdef SO_NOSIGPIPE
    setsockopt(W.fd, SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));
#endif
    if (key) { hi.kind = 18; hi.size = 16; memcpy(hi.key, key, 16); }
    win_send(&hi, key ? sizeof hi : 12);
    win_get(win_buf, 8);
    win_get(win_buf + 2, (win_buf[1] >> 16) * 4);
    if (W.on && (u8)win_buf[0] == 1) return 1;
    win_close();
    return 0;
}
// Connects to the server that DISPLAY names, and gives null, or why that did not work.
static const char *win_connect(void) {
    // Behind the file there is room for the longest lengths that can be in it.
    static u8 file[5 << 16];
    struct sockaddr_un to = {.sun_family = AF_UNIX};
    const char *num = getenv("DISPLAY"), *path = getenv("XAUTHORITY"), *home = getenv("HOME");
    if (!num || !*num) return "DISPLAY is not set";
    const char *where = "/tmp/.X11-unix/X";
    i64 n = 0, len = strlen(num);
#ifdef __APPLE__
    // XQuartz has the whole path of its socket there.
    if (*num == '/' && len < (i64)sizeof to.sun_path) memcpy(to.sun_path, num, len), where = "";
#endif
    if (len > 5 && !memcmp(num, "unix:", 5)) num += 4;
    if (*where && *num != ':') return "the X server that DISPLAY names is not on this machine";
    while (*num && *num != ':') num++;
    num += *num == ':';
    while ((u8)(num[n] - '0') < 10) n++;
    len = strlen(where);
    if (*where) { memcpy(to.sun_path, where, len); memcpy(to.sun_path + len, num, n < 9 ? n : 9); }
    // The keys to the servers.
    if (!path && home && (len = strlen(home)) < 4000) {
        memcpy(file, home, len);
        memcpy(file + len, "/.Xauthority", 13);
        path = (char *)file;
    }
    int fd = path ? open(path, O_RDONLY | O_CLOEXEC) : -1;
    i64 all = fd < 0 ? 0 : read(fd, file, 1 << 16);
    if (fd >= 0) close(fd);
    for (u8 *p = file, *end = file + all, *key;;) {
        // Each of them has two bytes for a kind of address, and then the address, the
        // number of the server, the kind of key and the key, each behind its length. Any
        // that fits is tried: there may be some from before, or of other machines. The
        // last try is without one.
        for (key = 0; !key && p < end;) {
            u8 *at[4];
            int size[4];
            p += 2;
            for (int i = 0; i < 4; i++) { size[i] = p[0] << 8 | p[1]; at[i] = p + 2; p += 2 + size[i]; }
            if (p <= end && size[3] == 16 && (!size[1] || (size[1] == n && !memcmp(at[1], num, n)))) key = at[3];
        }
        if (win_greet(&to, key)) return 0;
        if (key) continue;
        // It may have said why.
        u8 *b = (u8 *)win_buf;
        len = b[1];
        if (b[0] || !win_buf[0]) return "no X server answers where DISPLAY says";
        while (len && b[7 + len] <= ' ') len--;
        b[8 + len] = 0;
        return (char *)b + 8;
    }
}
UNUSED static void *win_open(O5 *c, i64 w, i64 h, i64 scale, void *title) {
    if (W.on) return sys_text(c, "there is one already");
    const char *why = win_connect();
    u8 *b = (u8 *)win_buf;
    // The first screen is behind the name of the maker and the formats.
    u8 *root = b + 40 + (*(uint16_t *)(b + 24) + 3 & ~3) + 8 * b[29];
    if (!why && root[38] != 24) why = "the screen does not have 24 bits for each dot", win_close();
    if (why) return sys_text(c, why);
    memset(win_keys, 0, sizeof win_keys);
    W.w = w;
    W.h = h;
    W.scale = scale;
    W.id = win_buf[3];
    uint32_t win = W.id, size = w * scale | h * scale << 16;
    // Black, and with events for keys, buttons, the mouse, also when it comes in, and the
    // focus.
    WIN_ASK(1, win, *(uint32_t *)root, 0, size, 1 << 16, 0, 0x802, 0, 0x20005F);
    // Copying tells nobody about it.
    WIN_ASK(55, win + 1, win, 1 << 16, 0);
    WIN_ASK(53 | 24 << 8, win + 2, win, size);
    // No event can come in between yet.
    uint32_t name = win_atom("_NET_WM_NAME"), utf8 = win_atom("UTF8_STRING"), asks = win_atom("WM_PROTOCOLS");
    W.gone = win_atom("WM_DELETE_WINDOW");
    win_note(asks, 4, 32, &W.gone, 1);
    // It cannot become smaller or larger.
    uint32_t hints[18] = {0x30};
    hints[5] = hints[7] = w * scale;
    hints[6] = hints[8] = h * scale;
    win_note(40, 41, 32, hints, 18);
    O5Str *s = title;
    win_note(name, utf8, 8, s->b, s->n < 1000 ? s->n : 1000);
    WIN_ASK(8, win);
    return 0;
}
static void win_paint(const uint32_t *px, i64 n) {
    // The picture is put together out of sight, from strips that fit into a request.
    int wide = W.w * W.scale, high = W.h * W.scale, from = 0;
    uint32_t *begin = win_buf + 6, *to = begin;
    // The list belongs to the program, which may have made it shorter.
    if (n < (i64)W.w * W.h) return;
    for (int y = 0; y < high;) {
        const uint32_t *p = px + y / W.scale * W.w, *same = W.scale == 1 ? p : y % W.scale && to > begin ? to - wide : 0;
        if (same) { memcpy(to, same, wide * 4); to += wide; }
        else for (int x = 0; x < W.w; x++) for (int i = 0; i < W.scale; i++) *to++ = p[x];
        if (++y < high && to + wide <= win_buf + 65535) continue;
        uint32_t head[] = {72 | 2 << 8 | (to - win_buf) << 16, W.id + 2, W.id + 1, wide | (y - from) << 16, from << 16, 24 << 8};
        memcpy(win_buf, head, sizeof head);
        win_send(win_buf, (to - win_buf) * 4);
        to = begin;
        from = y;
    }
    WIN_ASK(62, W.id + 2, W.id, W.id + 1, 0, 0, wide | high << 16);
}
#ifdef __APPLE__
// The keys of XQuartz have the numbers of macOS.
static const u8 win_mac[128] = {
    30, 31, 32, 33, 35, 34, 44, 45, 46, 47, 0, 48, 16, 17, 18, 19, 21, 20, 2, 3, 4, 5, 7, 6, 13, 10, 8, 12, 9, 11, 27, 24,
    22, 26, 23, 25, 28, 38, 36, 40, 37, 39, 43, 51, 53, 49, 50, 52, 15, 57, 41, 14, 0, 1, 0, 0, 42, 58, 56, 29, 54, 100, 97, 0,
    [96] = 63, 64, 65, 61, 66, 67, 0, 87, [109] = 68, [111] = 88, [114] = 110, 102, 104, 111, 62, 107, 60, 109, 59, 105, 106, 108, 103,
};
#define WIN_PLACE(k) (win_mac[(k) - 8 & 127] ? win_mac[(k) - 8 & 127] + WIN_KEYS : 255)
#else
#define WIN_PLACE(k) (u8)((k) - 8 + WIN_KEYS)
#endif
// Takes all events that wait, and gives how far the wheel was turned.
static int win_events(void) {
    int wheel = 0;
    struct pollfd wait = {W.fd, POLLIN, 0};
    for (int i = 0; i < 256; i++) win_keys[i] &= 1;
    while (W.on && poll(&wait, 1, 0) > 0) {
        uint32_t e[8] = {0};
        win_get(e, 32);
        // Of keys 2 is down and 3 up, and of buttons 4 and 5.
        uint32_t kind = e[0] & 127, what = e[0] >> 8 & 255;
        if (kind >= 4 && kind <= 7) { W.x = (int16_t)e[6]; W.y = (int)e[6] >> 16; }
        if (kind == 4 && (what == 4 || what == 5)) wheel += 9 - 2 * what;
        if (kind >= 2 && kind <= 5) {
            // The second button is the one in the middle. Nothing has the last number.
            uint32_t k = kind < 4 ? WIN_PLACE(what) : what > 3 ? 255 : what ^ what >> 1;
            if (kind & 1) { win_keys[k] &= 2; W.up = k; W.up_time = e[1]; }
            // A key that is held goes up and down again at the same time.
            else win_keys[k] |= k == W.up && e[1] == W.up_time ? 1 : 3;
        }
        // What is let go while another window has the focus nobody tells.
        if (kind == 10) memset(win_keys, 0, sizeof win_keys);
        if (kind == 33 && e[3] == W.gone) win_close();
    }
    return wheel;
}
// The dot of the picture that a dot of the window is in, or the next one to it.
static i64 win_dot(int x, int n) { x /= W.scale; return x < 0 ? 0 : x < n ? x : n - 1; }
UNUSED static i64 win_show(O5 *c, void *pixels, double seconds) {
    O5List *l = pixels;
    if (seconds < 0) win_close();
    if (W.on) win_paint(l->d, l->n);
    if (W.on) win_wait(c, seconds);
    i64 wheel = win_events();
    return W.on ? win_dot(W.x, W.w) | win_dot(W.y, W.h) << 16 | (u64)wheel << 32 : -1;
}
#endif
