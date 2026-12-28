// A sound server for tests/snd.o5s that nobody hears: `snd DIR HOW`. It waits at
// DIR/pulse/native for one program, takes its samples as PulseAudio would, and writes them
// to DIR/heard. HOW is `plays`, `leaves` after a while, or `sleeps` and never answers.
#include <arpa/inet.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static int fd;
static int fail(const char *what) { printf("the server got %s\n", what); return 1; }
static int take(void *to, size_t n) {
    for (ssize_t r; n; to = (char *)to + r, n -= r) if ((r = read(fd, to, n)) <= 0) return 0;
    return 1;
}
// Answers with some numbers.
static void say(int n, const uint32_t *v) {
    uint32_t head[5] = {htonl(n * 5), -1};
    unsigned char b[20 + 5 * 8];
    memcpy(b, head, 20);
    for (int i = 0; i < n; i++) {
        uint32_t x = htonl(v[i]);
        b[20 + i * 5] = 'L';
        memcpy(b + 21 + i * 5, &x, 4);
    }
    // In two parts, which happens too.
    send(fd, b, 23, MSG_NOSIGNAL);
    usleep(200);
    send(fd, b + 23, n * 5 - 3, MSG_NOSIGNAL);
}
#define SAY(...) say(sizeof((uint32_t[]){__VA_ARGS__}) / 4, (uint32_t[]){__VA_ARGS__})

int main(int argc, char **argv) {
    struct sockaddr_un at = {AF_UNIX};
    char heard[200];
    static unsigned char b[1 << 20];
    snprintf(heard, sizeof heard, "%s/pulse", argv[1]);
    mkdir(heard, 0700);
    snprintf(at.sun_path, sizeof at.sun_path, "%s/pulse/native", argv[1]);
    snprintf(heard, sizeof heard, "%s/heard", argv[1]);
    FILE *out = fopen(heard, "wb");
    unlink(at.sun_path);
    int all = socket(AF_UNIX, SOCK_STREAM, 0);
    if (!out || bind(all, (void *)&at, sizeof at) || listen(all, 4)) return fail("no socket");
    struct pollfd p = {all, POLLIN};
    if (poll(&p, 1, 20000) < 1) return fail("no program");
    if (*argv[2] == 's') { sleep(20); return 0; }
    fd = accept(all, 0, 0);
    int owed = 0, got = 0, size = 4;
    for (uint32_t h[5];;) {
        p = (struct pollfd){fd, POLLIN};
        // It plays a little, and then it wants as much again.
        if (poll(&p, 1, 3) == 0) {
            if (owed >= 2048) { SAY(61, -1, 0, 2048); owed -= 2048; }
            continue;
        }
        if (!take(h, 20)) break;
        uint32_t n = ntohl(h[0]), tag;
        if (n > sizeof b || !take(b, n)) return fail("half of a message");
        if (h[1] == 0) {
            if (h[2] || h[3] || h[4] || n % size) return fail("samples for another place");
            fwrite(b, 1, n, out);
            owed += n;
            got += n;
            if (*argv[2] == 'l' && got > 20000) break;
            continue;
        }
        memcpy(&tag, b + 6, 4);
        tag = ntohl(tag);
        if (b[4] == 8) {
            int right = n == 276 && b[14] == 8;
            for (int i = 0; i < 256; i++) right &= b[20 + i] == (unsigned char)(i * 7);
            if (!right) return fail("another key");
            SAY(2, tag, 35);
        } else if (b[4] == 9) {
            if (n != 20 || strcmp((char *)b + 10, "tO5Script")) return fail("another name");
            SAY(2, tag);
        } else {
            // `float`s, or whole numbers of 16 bits from a small program.
            static const char want[2][49] = {
                "a\5\1\0\0\xAC\x44m\1\0L\xFF\xFF\xFF\xFFNL\xFF\xFF\xFF\xFF" "0L\0\0\x22\x74L\0\0\0\4L\xFF\xFF\xFF\xFFL\0\0\0\0v\1\0\1\0",
                "a\3\1\0\0\xAC\x44m\1\0L\xFF\xFF\xFF\xFFNL\xFF\xFF\xFF\xFF" "0L\0\0\x11\x3AL\0\0\0\2L\xFF\xFF\xFF\xFFL\0\0\0\0v\1\0\1\0",
            };
            if (b[4] != 3 || n != 65 || memcmp(b + 17, want[0], 48) && memcmp(b + 17, want[1], 48)) return fail("another stream");
            size = b[18] == 3 ? 2 : 4;
            SAY(2, tag, 0, 5, 8820);
        }
    }
    fclose(out);
    return 0;
}
