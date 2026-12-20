// SPDX-License-Identifier: GPL-3.0-or-later
// The test guest: the only program in a small virtual machine. It paints the fingers on the screen, reports keys
// and fingers on the serial port, and answers like the service in Android does.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

static void say(const char* f, ...) {
    char b[5000];
    va_list a;
    va_start(a, f);
    const int n = vsnprintf(b, sizeof(b), f, a);
    va_end(a);
    const int fd = open("/dev/ttyS0", O_WRONLY | O_NOCTTY);
    if (fd >= 0) {
        (void)!write(fd, b, (size_t)n);
        close(fd);
    }
}

static void loadModules(void) {
    // /modules/list has them in an order that works.
    FILE* l = fopen("/modules/list", "r");
    char name[256], path[300];
    while (l && fgets(name, sizeof(name), l)) {
        name[strcspn(name, "\n")] = 0;
        snprintf(path, sizeof(path), "/modules/%s", name);
        const int fd = open(path, O_RDONLY);
        if (fd < 0 || (syscall(SYS_finit_module, fd, "", 0) != 0 && errno != EEXIST)) say("module %s: %m\n", name);
        if (fd >= 0) close(fd);
    }
    if (l) fclose(l);
}

static uint32_t* screen;
static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;

static void box(int x, int y, int w, int h, uint32_t color) {
    for (int j = y < 0 ? 0 : y; j < y + h && j < (int)var.yres; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < (int)var.xres; i++)
            screen[(size_t)j * fix.line_length / 4 + (size_t)i] = color;
}

static int openScreen(void) {
    int fd = -1;
    for (int i = 0; i < 200 && (fd = open("/dev/fb0", O_RDWR)) < 0; i++) usleep(20000);
    if (fd < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &var) || ioctl(fd, FBIOGET_FSCREENINFO, &fix)) return 0;
    screen = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (screen == MAP_FAILED || var.bits_per_pixel != 32) return 0;
    say("screen %ux%u\n", var.xres, var.yres);
    // A mark in every corner, all different: it shows when the picture is mirrored or has wrong colours.
    box(0, 0, (int)var.xres, (int)var.yres, 0x102030);
    box(0, 0, 64, 64, 0xff0000);
    box((int)var.xres - 64, 0, 64, 64, 0x00ff00);
    box(0, (int)var.yres - 64, 64, 64, 0x0000ff);
    box((int)var.xres - 64, (int)var.yres - 64, 64, 64, 0xffffff);
    return 1;
}

static int openPort(void) {
    char path[300], name[64];
    for (int i = 0; i < 100; i++, usleep(20000)) {
        DIR* d = opendir("/sys/class/virtio-ports");
        for (struct dirent* e; d && (e = readdir(d));) {
            snprintf(path, sizeof(path), "/sys/class/virtio-ports/%s/name", e->d_name);
            FILE* f = fopen(path, "r");
            const int mine = f && fgets(name, sizeof(name), f) && !strncmp(name, "avm.agent", 9);
            if (f) fclose(f);
            if (!mine) continue;
            snprintf(path, sizeof(path), "/dev/%s", e->d_name);
            closedir(d);
            return open(path, O_RDWR | O_NONBLOCK);
        }
        if (d) closedir(d);
    }
    return -1;
}

static void sendJson(int port, const char* json) {
    const uint32_t n = (uint32_t)strlen(json);
    uint8_t h[8] = {0xA5, 0x5A, 1, 0, (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
    char* b = malloc(n + 8);
    memcpy(b, h, 8);
    memcpy(b + 8, json, n);
    for (uint32_t done = 0; done < n + 8;) {
        const ssize_t r = write(port, b + done, n + 8 - done);
        if (r > 0)
            done += (uint32_t)r;
        else if (errno == EAGAIN)
            usleep(1000);
        else
            break;
    }
    free(b);
}

static long number(const char* json, const char* key) {
    const char* p = strstr(json, key);
    return p ? strtol(p + strlen(key), NULL, 10) : -1;
}

// Enough of docs/agent-protocol.md for the tests
static void answer(int port, const char* m) {
    const long id = number(m, "\"id\":");
    char b[600];
    say("agent %s\n", m);
#define IS(x) strstr(m, "\"method\":\"" x "\"")
    if (IS("hello"))
        snprintf(b, sizeof(b), "{\"id\":0,\"result\":{\"protocol\":1,\"android\":\"test\"}}");
    else if (IS("apps.list"))
        snprintf(b, sizeof(b),
                 "{\"id\":%ld,\"result\":[{\"package\":\"org.example.one\",\"label\":\"示例一\",\"version\":\"1.0\"},"
                 "{\"package\":\"org.example.two\",\"label\":\"示例二\",\"version\":\"2.0\"}]}", id);
    else if (IS("apps.icon"))  // four by four pixels, blue
        snprintf(b, sizeof(b), "{\"id\":%ld,\"result\":{\"png\":\"iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAIAAAAmkwkpAAAAEElEQVR42mMwKLgA"
                 "RwzEcQBMUhcB1OutkAAAAABJRU5ErkJggg==\"}}", id);
    else if (IS("file.begin"))
        snprintf(b, sizeof(b), "{\"id\":%ld,\"result\":{\"stream\":7}}", id);
    else if (IS("unknown"))
        snprintf(b, sizeof(b), "{\"id\":%ld,\"error\":\"no such method\"}", id);
    else
        snprintf(b, sizeof(b), "{\"id\":%ld,\"result\":{}}", id);
    sendJson(port, b);
    if (IS("clipboard.set")) sendJson(port, "{\"event\":\"clipboard\",\"params\":{\"text\":\"from guest\"}}");
    if (strstr(m, "\"action\":\"shutdown\"")) {
        sync();
        reboot(RB_POWER_OFF);
    }
    if (strstr(m, "\"action\":\"reboot\"")) reboot(RB_AUTOBOOT);
}

static uint8_t in[1 << 21];
static size_t have;

static void readPort(int port) {
    static long received, acknowledged;
    ssize_t r;
    while ((r = read(port, in + have, sizeof(in) - have - 1)) > 0) {
        have += (size_t)r;
        for (;;) {
            if (have < 8) break;
            const uint32_t n = in[4] | (uint32_t)in[5] << 8 | (uint32_t)in[6] << 16 | (uint32_t)in[7] << 24;
            if (have < 8 + (size_t)n) break;
            if (in[2] == 1) {
                const uint8_t next = in[8 + n];
                in[8 + n] = 0;
                if (strstr((char*)in + 8, "file.begin")) received = acknowledged = 0;
                answer(port, (char*)in + 8);
                in[8 + n] = next;
            } else {
                received += n - 4;
                if (received - acknowledged >= 200000 || n < 65540) {
                    char b[100];
                    snprintf(b, sizeof(b), "{\"event\":\"file.ack\",\"params\":{\"stream\":7,\"received\":%ld}}", received);
                    sendJson(port, b);
                    acknowledged = received;
                }
            }
            have -= 8 + n;
            memmove(in, in + 8 + n, have);
        }
    }
}

int main(void) {
    mkdir("/proc", 0755);
    mkdir("/sys", 0755);
    mkdir("/dev", 0755);
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    loadModules();
    char cmdline[4096] = "";
    const int c = open("/proc/cmdline", O_RDONLY);
    if (c >= 0 && read(c, cmdline, sizeof(cmdline) - 1) > 0) say("cmdline %s", cmdline);
    if (!openScreen()) say("no screen\n");

    struct pollfd p[16];
    int n = 0;
    usleep(200000);
    for (int i = 0; i < 12; i++) {
        char path[40], name[80] = "";
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        const int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        ioctl(fd, EVIOCGNAME(sizeof(name)), name);
        struct input_absinfo a = {0};
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &a);
        say("input %s max %d\n", name, a.maximum);
        p[n++] = (struct pollfd){fd, POLLIN, 0};
    }
    const int inputs = n, port = openPort();
    if (port >= 0) {
        p[n++] = (struct pollfd){port, POLLIN, 0};
        sendJson(port, "{\"event\":\"hello\",\"params\":{\"protocol\":1,\"android\":\"test\"}}");
    }
    say("ready\n");

    int slot = 0, x[16] = {0}, y[16] = {0}, down[16] = {0}, changed[16] = {0};
    for (;;) {
        if (poll(p, (nfds_t)n, -1) < 0) continue;
        if (port >= 0 && p[inputs].revents) {
            if (p[inputs].revents & POLLIN) readPort(port);
            if (p[inputs].revents & POLLHUP) usleep(20000);  // the program is not there
        }
        for (int i = 0; i < inputs; i++) {
            struct input_event e;
            while (read(p[i].fd, &e, sizeof(e)) == (ssize_t)sizeof(e)) {
                if (e.type == EV_KEY && e.code < BTN_MISC && e.value != 2) say("key %d %d\n", e.code, e.value);
                if (e.type == EV_ABS && e.code == ABS_MT_SLOT) slot = e.value & 15;
                if (e.type == EV_ABS && e.code == ABS_MT_POSITION_X) x[slot] = e.value, changed[slot] |= 1;
                if (e.type == EV_ABS && e.code == ABS_MT_POSITION_Y) y[slot] = e.value, changed[slot] |= 1;
                if (e.type == EV_ABS && e.code == ABS_MT_TRACKING_ID) down[slot] = e.value >= 0, changed[slot] |= 2;
                if (e.type != EV_SYN || e.code != SYN_REPORT) continue;
                for (int s = 0; s < 16; s++) {
                    if (!changed[s]) continue;
                    const int px = (int)((int64_t)x[s] * var.xres / 32768), py = (int)((int64_t)y[s] * var.yres / 32768);
                    say("touch %d %s %d %d\n", s, changed[s] == 1 ? "move" : down[s] ? "down" : "up", px, py);
                    static const uint32_t kColors[] = {0xffff00, 0xff8000, 0x00ffff, 0xff00ff};
                    if (screen && down[s]) box(px - 8, py - 8, 16, 16, kColors[s & 3]);
                    changed[s] = 0;
                }
            }
        }
    }
}
