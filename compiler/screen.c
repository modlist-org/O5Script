// The window of `std.win`. It comes behind sys.c, and only when a program uses it. Every
// system has these two:
//     win_start(w, h, scale, title)  opens it, and says whether it is there; if not,
//                                    `WIN_NOT` has noted why
//     win_show(pixels, seconds)      shows them, waits for so long, takes what happened since
//                                    the last time and tells `win_mouse` about it. Says
//                                    whether the window is still there. Less than 0 seconds
//                                    close it
// Here is the one for X11, which also shows it on Wayland and on macOS with XQuartz. It
// speaks to the server by its socket, so it needs no library.

// ---- Keys, on every system ----

// What the program wants to know, as keys.o5s has found out: whether keys are down or new, of
// the keyboard or the mouse, about the mouse where it is and how its wheel turns, and whether
// there are names that are only known when it runs. The rest is left out.
#ifndef O5_ASKS
#define O5_ASKS -1
#endif
enum { WIN_DOWN = O5_ASKS & 1, WIN_NEW = O5_ASKS & 2, WIN_KEY = O5_ASKS & 4, WIN_BUTTON = O5_ASKS & 8, WIN_ANY = O5_ASKS & 12, WIN_PLACE = O5_ASKS & 16, WIN_WHEEL = O5_ASKS & 32, WIN_NAMES = O5_ASKS & 64 };
UNUSED INL i64 win_asks(O5 *c) { (void)c; return O5_ASKS; }
// Of each key 1 while it is down, and behind all of them 1 if that is new. Number 0 is no key,
// and never down. A page has both in one byte. `bits` is 1 for the first and 2 for the other.
#ifdef __wasi__
static u8 win_keys[256];
#define WIN_HAS(n, bits) (win_keys[n] & (bits))
#define WIN_SET(n, bits) (win_keys[n] = (bits))
#else
static u8 win_keys[512];
#define WIN_HAS(n, bits) win_keys[(n) + ((bits) & 2) * 128]
#define WIN_SET(n, bits) (win_keys[n] = (bits) & 1, win_keys[(n) + 256] = (bits) >> 1)
// Before each round of events nothing is new.
#define WIN_BEGIN() do { if (WIN_NEW) memset(win_keys + 256, 0, 256); } while (0)
// Nobody knows any more what is down.
__attribute__((noinline)) UNUSED static void win_forget(void) { memset(win_keys, 0, sizeof win_keys); }
#endif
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
// Whether one of these bits is set for a key, or for any of those with spaces between them.
UNUSED static i64 win_key(O5 *c, void *names, i64 bits) {
    (void)c;
    O5Str *s = names;
    i64 any = 0;
    for (const u8 *p = s->b, *end = p + s->n, *q; p < end; p = q + 1) {
        for (q = p; q < end && *q != ' ';) q++;
        any |= WIN_HAS(win_code(p, q - p), bits);
    }
    return any != 0;
}
// These bits of the key with this number: what the compiler makes of a name that it knows, see
// keys.o5s.
UNUSED INL i64 win_state(O5 *c, i64 n, i64 bits) { (void)c; return WIN_HAS(n, bits); }
// The same for a text with the numbers of some keys. `kinds` is only for the compiler.
UNUSED static i64 win_codes(O5 *c, void *names, i64 bits, i64 kinds) {
    (void)c, (void)kinds;
    O5Str *s = names;
    i64 any = 0;
    for (i64 i = 0; i < s->n; i++) any |= WIN_HAS(s->b[i], bits);
    return any != 0;
}

// ---- The mouse, and why there is no window ----

// Where it was in the last frame, as x | y << 16 | wheel << 32. What nobody asks for is only
// written, and C compilers leave that out.
static i64 win_at;
UNUSED static i64 win_mouse(O5 *c) { (void)c; return win_at; }
UNUSED static void win_point(O5 *c, i64 at) { (void)c; win_at = at; }

// `return WIN_NOT(text);` when there will be no window. With `--terse` only a program that asks
// has the texts.
#if defined O5_TERSE && !defined O5_HAS_win_why
#define WIN_NOT(why) 0
#define WIN_SAID ""
#else
static const char *win_not;
#define WIN_NOT(why) (win_not = (why), 0)
#define WIN_SAID win_not
#endif
UNUSED static void *win_why(O5 *c) { return sys_text(c, WIN_SAID); }
// Says so, and ends the program. This is no part of std/win.o5s, since it takes no memory here.
COLD UNUSED __attribute__((noreturn)) static void win_none(O5 *c) {
#ifdef O5_TERSE
    (void)c;
    o5_stop();
#else
    const char *say[] = {"there is no window: ", WIN_SAID, "\n"};
    o5_flush(c);
    for (int i = 0; i < 3; i++) {
#ifdef O5_BARE
        o5_put(2, say[i], strlen(say[i]));
#else
        o5_write_err(c, sys_text(c, say[i]));
#endif
    }
    o5_exit(c, 1);
#endif
}

// ---- For the terminal, which std/win.o5s does on its own ----

// The number of the key with this sign, or 0. A program without the names has the signs, from
// the key `1` on; nobody asks here for those with another name.
UNUSED static i64 win_char(O5 *c, i64 sign) {
    (void)c;
    u8 b = sign;
    if (WIN_NAMES) return win_code(&b, 1);
    static const char signs[] = "1234567890-=\n\nqwertyuiop[]\n\nasdfghjkl;'`\n\\zxcvbnm,./";
    for (int i = 0; signs[i]; i++) if (signs[i] == b) return i + 2 + WIN_KEYS;
    return 0;
}
UNUSED static void win_press(O5 *c, i64 n, i64 bits) { (void)c; if (n > 0 && n < 256) WIN_SET(n, bits); }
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
#ifdef _WIN32
    // `Sleep` may take 15 ms longer than it should. This clock is there since Windows 10.
    static HANDLE timer;
    if (!timer) timer = CreateWaitableTimerExW(0, 0, 2, 0x1F0003);
    LARGE_INTEGER t = {.QuadPart = (i64)(seconds * -1e7)};
    if (timer && t.QuadPart < 0 && SetWaitableTimer(timer, &t, 0, 0, 0, 0)) {
        o5_flush(c);
        WaitForSingleObject(timer, INFINITE);
        return;
    }
#endif
    sys_sleep(c, seconds);
}

#ifdef __wasi__

// ---- A page in a browser ----

// These are functions of the page: see page.html. The first one tells it where `win_keys`
// is. The second one does all that `win_show` has to, and as long as it takes, the program
// stands still and the page goes on.
__attribute__((import_module("env"), import_name("o5_window"))) int win_page(int w, int h, int scale, const void *title, size_t n, u8 *keys);
__attribute__((import_module("env"), import_name("o5_show"))) double win_frame(const void *pixels, double seconds);
// How many dots it has, or 0 without one.
static i64 win_dots;
static int win_start(i64 w, i64 h, i64 scale, const O5Str *s) {
    if (win_dots) return WIN_NOT("there is one already");
    if (!win_page(w, h, scale, s->b, s->n, win_keys)) return WIN_NOT("the page has none");
    win_dots = w * h;
    return 1;
}
UNUSED static i64 win_show(O5 *c, void *pixels, double seconds) {
    O5List *l = pixels;
    if (!win_dots) return 0;
    if (o5_each_frame) o5_each_frame(c);
    o5_flush(c);
    // The list belongs to the program, which may have made it shorter.
    win_at = win_frame(l->n < win_dots ? 0 : l->d, seconds);
    if (win_at == -1) win_dots = 0;
    return win_dots != 0;
}
#else
// Where the mouse is in the window, in dots of the screen.
static int win_x, win_y;
// How many dots the picture has, and how many of the screen each of them has. Of a program that
// opens one window, with numbers, the compiler has said so already.
#ifdef O5_WIN_W
enum { WIN_W = O5_WIN_W, WIN_H = O5_WIN_H, WIN_SCALE = O5_WIN_SCALE };
#define WIN_SIZED(w, h, scale) (void)(w), (void)(h), (void)(scale)
#else
static int win_w, win_h, win_scale;
#define WIN_W win_w
#define WIN_H win_h
#define WIN_SCALE win_scale
#define WIN_SIZED(w, h, scale) (win_w = (w), win_h = (h), win_scale = (scale))
#endif
// The other systems have a struct `W` with the window, and these three:
//     win_close()             ends it, also when there is none
//     win_paint(pixels, n)    shows them
//     win_events()            takes all that waits, and gives how far the wheel was turned
#ifdef _WIN32

// ---- Windows ----

// All that is not in `kernel32`. It is only loaded when a window is opened, so that no
// program has to be linked to more libraries.
#define WIN_CALLS(X) X(SetProcessDPIAware) X(LoadCursorA) X(RegisterClassW) X(AdjustWindowRect) X(CreateWindowExW) X(DestroyWindow) X(GetDC) \
    X(PeekMessageW) X(DispatchMessageW) X(DefWindowProcW) X(SetCapture) X(ReleaseCapture) X(StretchDIBits)
#define WIN_NUMBER(f) WIN_##f,
#define WIN_NAME(f) #f "\0"
enum { WIN_CALLS(WIN_NUMBER) WIN_N };
static void *win_calls[WIN_N];
#define WIN(f) ((__typeof__(f) *)win_calls[WIN_##f])

static struct { HWND on; HDC dc; int turned; } W;

static void win_close(void) {
    if (W.on) WIN(DestroyWindow)(W.on);
    W.on = 0;
}
static LRESULT CALLBACK win_told(HWND h, UINT m, WPARAM a, LPARAM b) {
    // The number of a key or a button, and whether it went down.
    int k = 0, down = 0;
    if ((WIN_BUTTON || WIN_PLACE) && m >= WM_MOUSEMOVE && m <= WM_MBUTTONUP) {
        win_x = (int16_t)b;
        win_y = (int16_t)(b >> 16);
        if (WIN_BUTTON && m > WM_MOUSEMOVE) {
            k = (m - WM_LBUTTONDOWN) / 3 + 1;
            down = (m - WM_LBUTTONDOWN) % 3 == 0;
            // Or nobody would tell when it is let go outside of the window.
            if (down) WIN(SetCapture)(h);
            else if (!(a & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON))) WIN(ReleaseCapture)();
        }
    }
    if (WIN_KEY && (m == WM_KEYDOWN || m == WM_KEYUP || m == WM_SYSKEYDOWN || m == WM_SYSKEYUP)) {
        k = b >> 16 & 127;
        // Some keys came later and share a number with another one: these are at the right,
        // and those from `home` to `delete`.
        if (b >> 24 & 1) k = k == 29 ? 97 : k == 56 ? 100 : k >= 71 && k <= 83 ? "fgh\0i\0j\0klmno"[k - 71] : 0;
        if (k) k += WIN_KEYS;
        down = !(b >> 31 & 1);
        // It comes again and again while it is held.
        if (down && b >> 30 & 1) k = 0;
    }
    if (k) win_keys[k] = down;
    if (k && down) win_keys[k + 256] = 1;
    if (WIN_WHEEL && m == WM_MOUSEWHEEL) W.turned += (int16_t)(a >> 16);
    // What is let go while another window has the focus nobody tells.
    if (WIN_ANY && m == WM_KILLFOCUS) win_forget();
    if (m == WM_CLOSE) { win_close(); return 0; }
    // Alt alone would open a menu that is not there, and everything would wait for its end.
    if (m == WM_SYSCOMMAND && (a & 0xFFF0) == SC_KEYMENU) return 0;
    return WIN(DefWindowProcW)(h, m, a, b);
}
static int win_start(i64 w, i64 h, i64 scale, const O5Str *s) {
    if (W.on) return WIN_NOT("there is one already");
    HMODULE user = LoadLibraryA("user32.dll"), gdi = LoadLibraryA("gdi32.dll");
    void **to = win_calls;
    for (const char *s = WIN_CALLS(WIN_NAME); *s; s += strlen(s) + 1, to++)
        if (!(*to = (void *)GetProcAddress(user, s)) && !(*to = (void *)GetProcAddress(gdi, s))) return WIN_NOT("this Windows has none");
    if (WIN_ANY) win_forget();
    WIN_SIZED(w, h, scale);
    // Or Windows would make all of it larger on a screen with small dots, and blur it.
    WIN(SetProcessDPIAware)();
    // With a device for itself, which stays the same.
    WNDCLASSW kind = {.style = CS_OWNDC, .lpfnWndProc = win_told, .hInstance = GetModuleHandleW(0), .hCursor = WIN(LoadCursorA)(0, (void *)32512), .lpszClassName = L"o5s"};
    WIN(RegisterClassW)(&kind);
    // It cannot become smaller or larger.
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE;
    RECT r = {0, 0, w * scale, h * scale};
    WIN(AdjustWindowRect)(&r, style, 0);
    W.on = WIN(CreateWindowExW)(0, kind.lpszClassName, o5_wide((char *)s->b), style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, 0, 0, kind.hInstance, 0);
    if (!W.on) return WIN_NOT("Windows opens none here");
    W.dc = WIN(GetDC)(W.on);
    // One that was started by a double click has a console that nobody asked for.
    if (GetConsoleProcessList(&(DWORD){0}, 1) == 1) FreeConsole();
    return 1;
}
static void win_paint(const uint32_t *px, i64 n) {
    BITMAPINFO how = {{sizeof how.bmiHeader, WIN_W, -WIN_H, 1, 32}};
    // The list belongs to the program, which may have made it shorter.
    if (n >= (i64)WIN_W * WIN_H) WIN(StretchDIBits)(W.dc, 0, 0, WIN_W * WIN_SCALE, WIN_H * WIN_SCALE, 0, 0, WIN_W, WIN_H, px, &how, DIB_RGB_COLORS, SRCCOPY);
}
static int win_events(void) {
    MSG m;
    WIN_BEGIN();
    while (WIN(PeekMessageW)(&m, 0, 0, 0, PM_REMOVE)) WIN(DispatchMessageW)(&m);
    if (!WIN_WHEEL) return 0;
    // Some wheels have steps that are smaller than one.
    int wheel = W.turned / WHEEL_DELTA;
    W.turned %= WHEEL_DELTA;
    return wheel;
}
#else

// ---- X11 ----

#ifndef O5_BARE
#include <sys/un.h>
#endif

static struct {
    int on, fd;
    // Our first number for things of the server: the window. The one behind it says how to
    // paint, and then comes the picture.
    uint32_t id;
    // What the server calls the wish to close the window.
    uint32_t gone;
    // The key that went up or down last, and when.
    u64 last;
} W;
// One request, or what comes first from the server: 65535 words, and two more.
static uint32_t win_buf[65538];

static void win_close(void) {
    if (W.on) close(W.fd);
    W.on = 0;
}
// What went through, or less than 0, which is `-EINTR` when a signal came in between.
#if defined O5_BARE && defined __linux__
#define WIN_PUT(p, n) o5_kernel(44, W.fd, (i64)(p), n, MSG_NOSIGNAL, 0, 0)
#define WIN_TAKE(p, n) o5_kernel3(SYS_READ, W.fd, (i64)(p), n)
#else
static i64 win_went(i64 r) { return r < 0 && errno == EINTR ? -EINTR : r; }
#define WIN_PUT(p, n) win_went(send(W.fd, p, n, MSG_NOSIGNAL))
#define WIN_TAKE(p, n) win_went(read(W.fd, p, n))
#endif
// When the server is gone, so is the window.
static void win_send(const void *p, i64 n) {
    for (i64 r; W.on && n; p = (const u8 *)p + r, n -= r) {
        while ((r = WIN_PUT(p, n)) == -EINTR);
        if (r <= 0) { win_close(); return; }
    }
}
static void win_get(void *to, i64 n) {
    for (i64 r; W.on && n; to = (u8 *)to + r, n -= r) {
        while ((r = WIN_TAKE(to, n)) == -EINTR);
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
    static struct { u8 order, pad; uint16_t major, minor, kind, size, end; char name[20]; u8 key[16]; } hi = {'l', 0, 11, 0, 0, 0, 0, "MIT-MAGIC-COOKIE-1"};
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
    hi.kind = key ? 18 : 0;
    hi.size = key ? 16 : 0;
    if (key) memcpy(hi.key, key, 16);
    win_send(&hi, key ? sizeof hi : 12);
    win_get(win_buf, 8);
    win_get(win_buf + 2, (win_buf[1] >> 16) * 4);
    if (W.on && (u8)win_buf[0] == 1) return 1;
    win_close();
    return 0;
}
// Connects to the server that DISPLAY names, and says whether that worked.
static int win_connect(void) {
    // Behind the file there is room for the longest lengths that can be in it.
    static u8 file[5 << 16];
    enum { FRONT = sizeof "/tmp/.X11-unix/X" - 1 };
    static struct sockaddr_un to = {.sun_family = AF_UNIX, .sun_path = "/tmp/.X11-unix/X"};
    const char *num = getenv("DISPLAY"), *path = getenv("XAUTHORITY"), *home = getenv("HOME");
    if (!num || !*num) return WIN_NOT("DISPLAY is not set");
    int whole = 0;
    i64 n = 0, len = strlen(num);
#ifdef __APPLE__
    // XQuartz has the whole path of its socket there.
    if (*num == '/' && len < (i64)sizeof to.sun_path) memcpy(to.sun_path, num, len + 1), whole = 1;
#endif
    if (len > 5 && !memcmp(num, "unix:", 5)) num += 4;
    if (!whole && *num != ':') return WIN_NOT("the X server that DISPLAY names is not on this machine");
    while (*num && *num != ':') num++;
    num += *num == ':';
    while ((u8)(num[n] - '0') < 10) n++;
    len = n < 9 ? n : 9;
    if (!whole) { memcpy(to.sun_path + FRONT, num, len); to.sun_path[FRONT + len] = 0; }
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
        if (win_greet(&to, key)) return 1;
        if (key) continue;
        // It may have said why.
        u8 *b = (u8 *)win_buf;
        len = b[1];
        if (b[0] || !win_buf[0]) return WIN_NOT("no X server answers where DISPLAY says");
        while (len && b[7 + len] <= ' ') len--;
        b[8 + len] = 0;
        return WIN_NOT((char *)b + 8);
    }
}
static int win_start(i64 w, i64 h, i64 scale, const O5Str *s) {
    if (W.on) return WIN_NOT("there is one already");
    if (!win_connect()) return 0;
    u8 *b = (u8 *)win_buf;
    // The first screen is behind the name of the maker and the formats.
    u8 *root = b + 40 + (*(uint16_t *)(b + 24) + 3 & ~3) + 8 * b[29];
    if (root[38] != 24) { win_close(); return WIN_NOT("the screen does not have 24 bits for each dot"); }
    if (WIN_ANY) win_forget();
    WIN_SIZED(w, h, scale);
    W.id = win_buf[3];
    uint32_t win = W.id, size = w * scale | h * scale << 16;
    // Black, and with events for keys, buttons, the mouse, also when it comes in, and the
    // focus, as far as somebody wants to know.
    uint32_t events = (WIN_KEY ? 3 : 0) | (WIN_BUTTON ? 12 : WIN_WHEEL ? 4 : 0) | (WIN_PLACE ? 0x50 : 0) | (WIN_ANY ? 0x200000 : 0);
    WIN_ASK(1, win, *(uint32_t *)root, 0, size, 1 << 16, 0, 0x802, 0, events);
    // Copying tells nobody about it.
    WIN_ASK(55, win + 1, win, 1 << 16, 0);
    WIN_ASK(53 | 24 << 8, win + 2, win, size);
    // No event can come in between yet.
    uint32_t name = win_atom("_NET_WM_NAME"), utf8 = win_atom("UTF8_STRING"), asks = win_atom("WM_PROTOCOLS");
    W.gone = win_atom("WM_DELETE_WINDOW");
    win_note(asks, 4, 32, &W.gone, 1);
    // It cannot become smaller or larger.
    static uint32_t hints[18] = {0x30};
    hints[5] = hints[7] = w * scale;
    hints[6] = hints[8] = h * scale;
    win_note(40, 41, 32, hints, 18);
    win_note(name, utf8, 8, s->b, s->n < 1000 ? s->n : 1000);
    WIN_ASK(8, win);
    return 1;
}
static void win_paint(const uint32_t *px, i64 n) {
    // The picture is put together out of sight, from strips that fit into a request.
    int wide = WIN_W * WIN_SCALE, high = WIN_H * WIN_SCALE, from = 0;
    uint32_t *begin = win_buf + 6, *to = begin;
    // The list belongs to the program, which may have made it shorter.
    if (n < (i64)WIN_W * WIN_H) return;
    for (int y = 0; y < high;) {
        const uint32_t *p = px + y / WIN_SCALE * WIN_W;
#ifdef __OPTIMIZE_SIZE__
        const uint32_t *same = 0;
#else
        const uint32_t *same = WIN_SCALE == 1 ? p : y % WIN_SCALE && to > begin ? to - wide : 0;
#endif
        if (same) { memcpy(to, same, wide * 4); to += wide; }
        else for (int x = 0; x < WIN_W; x++) for (int i = 0; i < WIN_SCALE; i++) *to++ = p[x];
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
#define WIN_CODE(k) (win_mac[(k) - 8 & 127] ? win_mac[(k) - 8 & 127] + WIN_KEYS : 255)
#else
#define WIN_CODE(k) (u8)((k) - 8 + WIN_KEYS)
#endif
// Takes all events that wait, and gives how far the wheel was turned.
static int win_events(void) {
    int wheel = 0;
    struct pollfd wait = {W.fd, POLLIN, 0};
    WIN_BEGIN();
    while (W.on && poll(&wait, 1, 0) > 0) {
        uint32_t e[8] = {0};
        win_get(e, 32);
        // Of keys 2 is down and 3 up, and of buttons 4 and 5.
        uint32_t kind = e[0] & 127, what = ((u8 *)e)[1];
        if (WIN_PLACE && kind >= 4 && kind <= 7) { win_x = (int16_t)e[6]; win_y = (int)e[6] >> 16; }
        if (WIN_WHEEL && kind == 4 && (what == 4 || what == 5)) wheel += 9 - 2 * what;
        if (WIN_ANY && kind >= (WIN_KEY ? 2 : 4) && kind <= (WIN_BUTTON ? 5 : 3)) {
            // The second button is the one in the middle. Nothing has the last number.
            uint32_t k = kind < 4 ? WIN_CODE(what) : what > 3 ? 255 : what ^ what >> 1;
            int down = ~kind & 1;
            if (WIN_DOWN) win_keys[k] = down;
            // A key that is held goes up and down again at the same time.
            u64 now = (u64)e[1] << 8 | k;
            if (WIN_NEW && now != W.last) win_keys[k + 256] |= down;
            W.last = now;
        }
        // What is let go while another window has the focus nobody tells.
        if (WIN_ANY && kind == 10) win_forget();
        if (kind == 33 && e[3] == W.gone) win_close();
    }
    return wheel;
}
#endif

// ---- On all of them but in a page ----

// The dot of the picture that a dot of the window is in, or the next one to it.
static i64 win_dot(int x, int n) { x /= WIN_SCALE; return x < 0 ? 0 : x < n ? x : n - 1; }
UNUSED static i64 win_show(O5 *c, void *pixels, double seconds) {
    O5List *l = pixels;
    if (seconds < 0) win_close();
    if (W.on) win_paint(l->d, l->n);
    if (W.on) win_wait(c, seconds);
    i64 wheel = win_events();
    win_at = (WIN_PLACE ? win_dot(win_x, WIN_W) | win_dot(win_y, WIN_H) << 16 : 0) | (WIN_WHEEL ? (u64)wheel << 32 : 0);
    return W.on != 0;
}
#endif

// ---- On all of them ----

UNUSED static i64 win_open(O5 *c, i64 w, i64 h, i64 scale, void *title) {
    (void)c;
    i64 most = 16384;
    if (w <= 0 || h <= 0 || scale <= 0 || w > most || h > most || scale > most || w * scale > most || h * scale > most)
        return WIN_NOT("it can only be 1 to 16384 dots of the screen wide and high");
    return win_start(w, h, scale, title);
}
