/* Compares two results of a scene.
 *   compare REF TEST [--over T] [--percent P] [--psnr D] [--extra NAME]...
 * REF.raw and TEST.raw hold rgba8 pixels: at most P percent of the pixels may have a channel that differs by more
 * than T (0 to 255), and the PSNR must be at least D dB. REF.NAME.raw and TEST.NAME.raw must be equal byte for byte.
 * Prints one line; exits 0 when equal enough, 1 on a mismatch, a blank picture, or a missing or odd-sized file. */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *prefix, const char *name, size_t *size) {
    char path[4096];
    snprintf(path, sizeof path, "%s%s%s.raw", prefix, name ? "." : "", name ? name : "");
    FILE *f = fopen(path, "rb");
    if (!f) { printf("FAIL missing %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *p = malloc(n > 0 ? (size_t)n : 1);
    if (n <= 0 || !p || fread(p, 1, (size_t)n, f) != (size_t)n) { printf("FAIL empty or unreadable %s\n", path); exit(1); }
    fclose(f);
    *size = (size_t)n;
    return p;
}

/* A real picture has contrast and many colours. */
static bool blank(const uint8_t *p, size_t pixels) {
    double sum = 0, sq = 0;
    static uint8_t seen[1 << 15];
    size_t colours = 0;
    memset(seen, 0, sizeof seen);
    for (size_t i = 0; i < pixels; i++) {
        const uint8_t *c = p + i * 4;
        double l = 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
        sum += l;
        sq += l * l;
        uint32_t key = (uint32_t)(c[0] >> 3) << 10 | (uint32_t)(c[1] >> 3) << 5 | c[2] >> 3;
        colours += !seen[key];
        seen[key] = 1;
    }
    double mean = sum / (double)pixels;
    return sqrt(fmax(0, sq / (double)pixels - mean * mean)) < 4 || colours < 64;
}

int main(int argc, char **argv) {
    if (argc < 3 || argc % 2 == 0) { fprintf(stderr, "usage: compare REF TEST [--over T] [--percent P] [--psnr D] [--extra NAME]...\n"); return 2; }
    double over = 0, percent = 0, psnr_min = 0;
    bool fail = false;
    for (int i = 3; i < argc; i += 2) {
        if (!strcmp(argv[i], "--over")) over = atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--percent")) percent = atof(argv[i + 1]);
        else if (!strcmp(argv[i], "--psnr")) psnr_min = atof(argv[i + 1]);
        else if (strcmp(argv[i], "--extra")) { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    size_t nr, nt;
    uint8_t *r = load(argv[1], NULL, &nr), *t = load(argv[2], NULL, &nt);
    if (nr != nt || nr % 4) { printf("FAIL sizes %zu and %zu\n", nr, nt); return 1; }
    size_t pixels = nr / 4, differ = 0, beyond = 0;
    int most[4] = {0};
    double err = 0;
    for (size_t i = 0; i < pixels; i++) {
        int worst = 0;
        for (int c = 0; c < 4; c++) {
            int d = abs((int)r[i * 4 + (size_t)c] - (int)t[i * 4 + (size_t)c]);
            if (d > most[c]) most[c] = d;
            if (d > worst) worst = d;
            err += d * d;
        }
        differ += worst > 0;
        beyond += worst > over;
    }
    double psnr = err > 0 ? 10 * log10(255.0 * 255.0 * (double)nr / err) : INFINITY;
    double pd = 100.0 * (double)differ / (double)pixels, pb = 100.0 * (double)beyond / (double)pixels;
    bool br = blank(r, pixels), bt = blank(t, pixels);
    fail |= br || bt || pb > percent || psnr < psnr_min;
    char notes[1024] = "";
    size_t at = 0;
    for (int i = 3; i < argc; i += 2) if (!strcmp(argv[i], "--extra") && at < sizeof notes - 1) {
        size_t a, b, k = 0;
        uint8_t *x = load(argv[1], argv[i + 1], &a), *y = load(argv[2], argv[i + 1], &b);
        while (k < a && k < b && x[k] == y[k]) k++;
        bool same = a == b && k == a;
        at += (size_t)snprintf(notes + at, sizeof notes - at, same ? " %s equal" : " %s DIFFERS at byte %zu of %zu/%zu", argv[i + 1], k, a, b);
        fail |= !same;
        free(x); free(y);
    }
    printf("%s max %d,%d,%d,%d differ %.4f%% over %.4f%% psnr %.1f", fail ? "FAIL" : "ok", most[0], most[1], most[2], most[3], pd, pb, psnr);
    if (br || bt) printf(" BLANK(%s%s%s)", br ? "ref" : "", br && bt ? "," : "", bt ? "test" : "");
    printf("%s\n", notes);
    free(r); free(t);
    return fail;
}
