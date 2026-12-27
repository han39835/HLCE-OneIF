#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define LAYERS 36
#define EMBD   4096
#define FOLD   25
#define TOTAL  (LAYERS * EMBD)

void combo(const float *a, const float *b, float *out) {
    for (int i = 0; i < TOTAL; i++) {
        uint32_t ua, ub;
        memcpy(&ua, &a[i], 4);
        memcpy(&ub, &b[i], 4);
        int layer = i / EMBD;
        if (layer < FOLD) {
            uint32_t mixed = (ua & 0xFFFF) | (ub & 0xFFFF0000);
            memcpy(&out[i], &mixed, 4);
        } else {
            uint32_t mixed = (ub & 0xFFFF) | (ua & 0xFFFF0000);
            memcpy(&out[i], &mixed, 4);
        }
    }
}

static float collapse(const float *data, int n) {
    float mx = -1e30f;
    for (int i = 0; i < n; i++)
        if (data[i] > mx) mx = data[i];
    return mx;
}

int main(int argc, char **argv) {
    const char *fa = argc > 1 ? argv[1] : "plate_a.bin";
    const char *fb = argc > 2 ? argv[2] : "plate_b.bin";
    const char *fo = argc > 3 ? argv[3] : "throne.bin";

    float *pa = malloc(TOTAL * sizeof(float));
    float *pb = malloc(TOTAL * sizeof(float));
    float *out = malloc(TOTAL * sizeof(float));
    FILE *f;

    f = fopen(fa, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", fa); return 1; }
    size_t got = fread(pa, sizeof(float), TOTAL, f);
    fclose(f);
    if (got != TOTAL) { fprintf(stderr, "plate_a: got %zu of %d\n", got, TOTAL); return 1; }

    f = fopen(fb, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", fb); return 1; }
    got = fread(pb, sizeof(float), TOTAL, f);
    fclose(f);
    if (got != TOTAL) { fprintf(stderr, "plate_b: got %zu of %d\n", got, TOTAL); return 1; }

    combo(pa, pb, out);

    f = fopen(fo, "wb");
    fwrite(out, sizeof(float), TOTAL, f);
    fclose(f);

    printf("throne: %d bytes (%d x %d)\n", TOTAL*4, LAYERS, EMBD);
    printf("fold at layer %d\n", FOLD);
    printf("  A max: ");
    for (int i = 0; i < LAYERS; i++) printf("%.2f ", collapse(pa+i*EMBD, EMBD));
    printf("\n  B max: ");
    for (int i = 0; i < LAYERS; i++) printf("%.2f ", collapse(pb+i*EMBD, EMBD));
    printf("\n  OUT max: ");
    for (int i = 0; i < LAYERS; i++) printf("%.2f ", collapse(out+i*EMBD, EMBD));
    printf("\n");

    free(pa); free(pb); free(out);
    return 0;
}
