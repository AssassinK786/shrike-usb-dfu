// SPDX-License-Identifier: MIT OR Apache-2.0
// Host simulator: ser_core.c behind a pty. Prints the slave path, serves until killed.
// usage: ser_sim [--drop N] [--flip N] [--maxbaud B]   (every Nth received byte chunk is dropped / has a bit flipped)
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <time.h>
#include "../src/ser_core.h"
static int fd, nreply, flip_n, drop_n;
static uint8_t stored[46408]; static int have_store, configured_ok, poweroffs;
static uint8_t img[46408];
static void tx(const uint8_t *d, size_t n) { if (write(fd, d, n) < 0) {} }
static void sb(uint32_t b) { fprintf(stderr, "[sim] baud %u\n", b); }
static void po(uint32_t ms) { (void)ms; poweroffs++; }
static bool cfg(const uint8_t *i) { configured_ok = 1; fprintf(stderr, "[sim] configure crc %08x\n", ser_crc32(i, 46408)); return true; }
static int sput(const uint8_t *i, size_t n) { memcpy(stored, i, n); have_store = 1; return 0; }
static const uint8_t *sget(void) { return have_store ? stored : NULL; }
static int ser(void) { have_store = 0; return 0; }
static bool isc(void) { return configured_ok; }
static const ser_ops_t ops = {tx, sb, po, cfg, sput, sget, ser, isc, 46408, "sim"};
static uint32_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000u + t.tv_nsec / 1000000; }
int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--drop")) drop_n = atoi(argv[++i]); else if (!strcmp(argv[i], "--flip")) flip_n = atoi(argv[++i]); }
    fd = posix_openpt(O_RDWR | O_NOCTTY); grantpt(fd); unlockpt(fd);
    struct termios t; tcgetattr(fd, &t); cfmakeraw(&t); tcsetattr(fd, TCSANOW, &t);
    printf("%s\n", ptsname(fd)); fflush(stdout);
    ser_init(&ops, img);
    uint8_t b[300]; int k = 0;
    fprintf(stderr, "[sim] boot noise follows\n"); tx((const uint8_t *)"ESP-ROM:esp32s3 boot...\r\n", 25);
    for (;;) {
        fd_set s; FD_ZERO(&s); FD_SET(fd, &s); struct timeval tv = {0, 10000};
        if (select(fd + 1, &s, 0, 0, &tv) > 0) {
            ssize_t n = read(fd, b, sizeof b);
            if (n > 0) {
                k++;
                if (drop_n && k % drop_n == 0) { fprintf(stderr, "[sim] drop\n"); n = 0; }
                else if (flip_n && k % flip_n == 0) { b[n / 2] ^= 0x10; fprintf(stderr, "[sim] flip\n"); }
                if (n > 0) ser_feed(b, n, ms());
            }
        }
        ser_tick(ms());
    }
}
