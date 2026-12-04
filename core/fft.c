/* Planetographia — FFT 2D radix 2 (la misma de Photometria, core/deconv.c).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "fft.h"

#include <math.h>
#include <stdlib.h>

static void fft1(float *d, int n, int inverse, const double *cw, const double *sw)
{
    /* inversión de bits */
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = d[2 * i]; d[2 * i] = d[2 * j]; d[2 * j] = t;
            t = d[2 * i + 1]; d[2 * i + 1] = d[2 * j + 1]; d[2 * j + 1] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        int step = n / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < len / 2; k++) {
                double c = cw[k * step], s = inverse ? sw[k * step] : -sw[k * step];
                float *a = d + 2 * (i + k), *b = d + 2 * (i + k + len / 2);
                double br = b[0] * c - b[1] * s, bi = b[0] * s + b[1] * c;
                b[0] = (float)(a[0] - br); b[1] = (float)(a[1] - bi);
                a[0] = (float)(a[0] + br); a[1] = (float)(a[1] + bi);
            }
    }
}

int pm_fft2d(float *d, int nx, int ny, int inverse)
{
    int n = nx > ny ? nx : ny;
    double *cw = malloc(sizeof(double) * (size_t)n), *sw = malloc(sizeof(double) * (size_t)n);
    float *col = malloc(sizeof(float) * 2 * (size_t)ny);
    if (!cw || !sw || !col) { free(cw); free(sw); free(col); return -1; }
    for (int y = 0; y < ny; y++) {
        for (int k = 0; k < nx; k++) { cw[k] = cos(2 * M_PI * k / nx); sw[k] = sin(2 * M_PI * k / nx); }
        fft1(d + 2 * (size_t)y * nx, nx, inverse, cw, sw);
    }
    for (int k = 0; k < ny; k++) { cw[k] = cos(2 * M_PI * k / ny); sw[k] = sin(2 * M_PI * k / ny); }
    for (int x = 0; x < nx; x++) {
        for (int y = 0; y < ny; y++) { col[2 * y] = d[2 * ((size_t)y * nx + x)]; col[2 * y + 1] = d[2 * ((size_t)y * nx + x) + 1]; }
        fft1(col, ny, inverse, cw, sw);
        for (int y = 0; y < ny; y++) { d[2 * ((size_t)y * nx + x)] = col[2 * y]; d[2 * ((size_t)y * nx + x) + 1] = col[2 * y + 1]; }
    }
    if (inverse) {
        float s = 1.0f / ((float)nx * ny);
        for (size_t i = 0; i < 2 * (size_t)nx * ny; i++) d[i] *= s;
    }
    free(cw); free(sw); free(col);
    return 0;
}

