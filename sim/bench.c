/*
 * Pedal Joker — host simulation testbench for the DSP effects core.
 * Generates test signals, runs every effect in float32 and Q15, dumps
 * raw outputs for Python analysis, measures impulse latency and throughput.
 *
 * Build (host):  clang -O2 -Ifirmware/dsp -o sim/out/bench sim/bench.c firmware/dsp/effects.c -lm
 * Run:           sim/out/bench.exe sim/out
 */
#include "effects.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SINE_LEN   48000              /* 1 s @ 48 kHz */
#define PLUCK_LEN  96000              /* 2 s */
#define BENCH_LEN  960000             /* 20 s */

static double now_ns(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static void dump_f32(const char *dir, const char *name, const float *x, int n)
{
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.f32", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
    fwrite(x, sizeof(float), n, f);
    fclose(f);
}

/* Karplus-Strong plucked string, low E */
static void gen_pluck(float *out, int n, float f0)
{
    int N = (int)(DSP_FS / f0);
    float *line = calloc(N, sizeof(float));
    unsigned seed = 12345;
    for (int i = 0; i < N; i++) {
        seed = seed * 1103515245 + 12345;
        line[i] = ((int)(seed >> 16) & 0x7fff) / 16384.0f - 1.0f;
    }
    int p = 0;
    float last = 0;
    for (int i = 0; i < n; i++) {
        float cur = line[p];
        float nxt = line[(p + 1) % N];
        float avg = 0.5f * (cur + nxt) * 0.996f;   /* damping */
        line[p] = avg;
        out[i] = cur;
        last = avg;
        p = (p + 1) % N;
    }
    (void)last;
    /* normalize to 0.6 peak, apply pick attack */
    float mx = 0;
    for (int i = 0; i < n; i++) if (fabsf(out[i]) > mx) mx = fabsf(out[i]);
    for (int i = 0; i < n; i++) {
        float att = 1.0f - expf(-(float)i / DSP_FS * 600.0f);
        out[i] = out[i] / mx * 0.6f * att;
    }
    free(line);
}

typedef struct {
    const char *name;
    int latency_samples;
    double ns_f32, ns_q15;
    size_t mem_f32, mem_q15;
} metric_t;

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    float *sine = malloc(SINE_LEN * sizeof(float));
    float *pluck = malloc(PLUCK_LEN * sizeof(float));
    float *sig = malloc(BENCH_LEN * sizeof(float));
    float *o_f = malloc(BENCH_LEN * sizeof(float));
    float *o_q = malloc(BENCH_LEN * sizeof(float));
    int16_t *sq = malloc(BENCH_LEN * sizeof(int16_t));

    for (int i = 0; i < SINE_LEN; i++)
        sine[i] = 0.5f * sinf(2.0f * (float)M_PI * 1000.0f * i / DSP_FS);
    gen_pluck(pluck, PLUCK_LEN, 82.41f);
    for (int i = 0; i < BENCH_LEN; i++)
        sig[i] = 0.5f * sinf(2.0f * (float)M_PI * 1000.0f * i / DSP_FS);

    dump_f32(dir, "in_sine", sine, SINE_LEN);
    dump_f32(dir, "in_pluck", pluck, PLUCK_LEN);

    /* PWL stimulus for the LTspice transient run (decimated to 24 kHz) */
    {
        char path[512];
        snprintf(path, sizeof(path), "%s/pluck.pwl", dir);
        FILE *f = fopen(path, "w");
        if (!f) { fprintf(stderr, "cannot open %s\n", path); exit(1); }
        for (int i = 0; i < PLUCK_LEN; i += 2)
            fprintf(f, "%.6f %.6f\n", (double)i / DSP_FS, pluck[i]);
        fclose(f);
    }

    metric_t metrics[5];
    int nm = 0;

    /* ---------------------------------------------------------- overdrive */
    {
        od_f32_t sf; od_q15_t sq15;
        od_f32_init(&sf, 8.0f, 0.6f, 0.7f);
        od_q15_init(&sq15, 8.0f, 0.6f, 0.7f);
        float *yf = malloc(SINE_LEN * sizeof(float));
        float *yq = malloc(SINE_LEN * sizeof(float));
        for (int i = 0; i < SINE_LEN; i++) {
            yf[i] = od_f32_run(&sf, sine[i]);
            yq[i] = od_q15_run(&sq15, (int16_t)lrintf(sine[i] * 32767.0f)) / 32768.0f;
        }
        dump_f32(dir, "od_sine_f32", yf, SINE_LEN);
        dump_f32(dir, "od_sine_q15", yq, SINE_LEN);
        od_f32_init(&sf, 8.0f, 0.6f, 0.7f);
        float *yp = malloc(PLUCK_LEN * sizeof(float));
        for (int i = 0; i < PLUCK_LEN; i++) yp[i] = od_f32_run(&sf, pluck[i]);
        dump_f32(dir, "od_pluck_f32", yp, PLUCK_LEN);
        free(yp);
        /* impulse latency */
        od_f32_init(&sf, 8.0f, 0.6f, 0.7f);
        int lat = 0;
        for (int i = 0; i < 1000; i++) {
            float y = od_f32_run(&sf, i == 0 ? 1.0f : 0.0f);
            if (fabsf(y) > 1e-4f) { lat = i; break; }
        }
        /* benchmark */
        od_f32_init(&sf, 8.0f, 0.6f, 0.7f);
        double t0 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_f[i] = od_f32_run(&sf, sig[i]);
        double t1 = now_ns();
        od_q15_init(&sq15, 8.0f, 0.6f, 0.7f);
        for (int i = 0; i < BENCH_LEN; i++) sq[i] = (int16_t)lrintf(sig[i] * 32767.0f);
        double t2 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_q[i] = od_q15_run(&sq15, sq[i]);
        double t3 = now_ns();
        metrics[nm++] = (metric_t){"overdrive", lat, (t1 - t0) / BENCH_LEN,
                                   (t3 - t2) / BENCH_LEN, sizeof(sf), sizeof(sq15)};
        free(yf); free(yq);
    }

    /* -------------------------------------------------------------- delay */
    {
        delay_f32_t *sf = calloc(1, sizeof(*sf));
        delay_q15_t *sq15 = calloc(1, sizeof(*sq15));
        delay_f32_init(sf, 250.0f, 0.4f, 0.35f);
        delay_q15_init(sq15, 250.0f, 0.4f, 0.35f);
        float *yf = malloc(SINE_LEN * sizeof(float));
        float *yq = malloc(SINE_LEN * sizeof(float));
        for (int i = 0; i < SINE_LEN; i++) {
            yf[i] = delay_f32_run(sf, sine[i]);
            yq[i] = delay_q15_run(sq15, (int16_t)lrintf(sine[i] * 32767.0f)) / 32768.0f;
        }
        dump_f32(dir, "delay_sine_f32", yf, SINE_LEN);
        dump_f32(dir, "delay_sine_q15", yq, SINE_LEN);
        delay_f32_init(sf, 250.0f, 0.4f, 0.35f);
        float *yp = malloc(PLUCK_LEN * sizeof(float));
        for (int i = 0; i < PLUCK_LEN; i++) yp[i] = delay_f32_run(sf, pluck[i]);
        dump_f32(dir, "delay_pluck_f32", yp, PLUCK_LEN);
        free(yp);
        delay_f32_init(sf, 250.0f, 0.4f, 1.0f);   /* fully wet: measure echo path */
        int lat = 0;
        for (int i = 0; i < 48000; i++) {
            float y = delay_f32_run(sf, i == 0 ? 1.0f : 0.0f);
            if (fabsf(y) > 1e-4f) { lat = i; break; }
        }
        delay_f32_init(sf, 250.0f, 0.4f, 0.35f);
        double t0 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_f[i] = delay_f32_run(sf, sig[i]);
        double t1 = now_ns();
        delay_q15_init(sq15, 250.0f, 0.4f, 0.35f);
        double t2 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_q[i] = delay_q15_run(sq15, sq[i]);
        double t3 = now_ns();
        metrics[nm++] = (metric_t){"delay", lat, (t1 - t0) / BENCH_LEN,
                                   (t3 - t2) / BENCH_LEN, sizeof(*sf), sizeof(*sq15)};
        free(yf); free(yq); free(sf); free(sq15);
    }

    /* ------------------------------------------------------------- tremolo */
    {
        trem_f32_t sf; trem_q15_t sq15;
        trem_f32_init(&sf, 5.0f, 0.8f);
        trem_q15_init(&sq15, 5.0f, 0.8f);
        float *yf = malloc(SINE_LEN * sizeof(float));
        float *yq = malloc(SINE_LEN * sizeof(float));
        for (int i = 0; i < SINE_LEN; i++) {
            yf[i] = trem_f32_run(&sf, sine[i]);
            yq[i] = trem_q15_run(&sq15, (int16_t)lrintf(sine[i] * 32767.0f)) / 32768.0f;
        }
        dump_f32(dir, "trem_sine_f32", yf, SINE_LEN);
        dump_f32(dir, "trem_sine_q15", yq, SINE_LEN);
        trem_f32_init(&sf, 5.0f, 0.8f);
        float *yp = malloc(PLUCK_LEN * sizeof(float));
        for (int i = 0; i < PLUCK_LEN; i++) yp[i] = trem_f32_run(&sf, pluck[i]);
        dump_f32(dir, "trem_pluck_f32", yp, PLUCK_LEN);
        free(yp);
        trem_f32_init(&sf, 5.0f, 0.8f);
        int lat = 0;
        for (int i = 0; i < 1000; i++) {
            float y = trem_f32_run(&sf, i == 0 ? 1.0f : 0.0f);
            if (fabsf(y) > 1e-4f) { lat = i; break; }
        }
        trem_f32_init(&sf, 5.0f, 0.8f);
        double t0 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_f[i] = trem_f32_run(&sf, sig[i]);
        double t1 = now_ns();
        trem_q15_init(&sq15, 5.0f, 0.8f);
        double t2 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_q[i] = trem_q15_run(&sq15, sq[i]);
        double t3 = now_ns();
        metrics[nm++] = (metric_t){"tremolo", lat, (t1 - t0) / BENCH_LEN,
                                   (t3 - t2) / BENCH_LEN, sizeof(sf), sizeof(sq15)};
        free(yf); free(yq);
    }

    /* -------------------------------------------------------------- chorus */
    {
        chorus_f32_t *sf = calloc(1, sizeof(*sf));
        chorus_q15_t *sq15 = calloc(1, sizeof(*sq15));
        chorus_f32_init(sf, 0.8f, 3.0f, 15.0f, 0.5f);
        chorus_q15_init(sq15, 0.8f, 3.0f, 15.0f, 0.5f);
        float *yf = malloc(SINE_LEN * sizeof(float));
        float *yq = malloc(SINE_LEN * sizeof(float));
        for (int i = 0; i < SINE_LEN; i++) {
            yf[i] = chorus_f32_run(sf, sine[i]);
            yq[i] = chorus_q15_run(sq15, (int16_t)lrintf(sine[i] * 32767.0f)) / 32768.0f;
        }
        dump_f32(dir, "chorus_sine_f32", yf, SINE_LEN);
        dump_f32(dir, "chorus_sine_q15", yq, SINE_LEN);
        chorus_f32_init(sf, 0.8f, 3.0f, 15.0f, 0.5f);
        float *yp = malloc(PLUCK_LEN * sizeof(float));
        for (int i = 0; i < PLUCK_LEN; i++) yp[i] = chorus_f32_run(sf, pluck[i]);
        dump_f32(dir, "chorus_pluck_f32", yp, PLUCK_LEN);
        free(yp);
        chorus_f32_init(sf, 0.8f, 3.0f, 15.0f, 1.0f);  /* fully wet: measure delay path */
        int lat = 0;
        for (int i = 0; i < 48000; i++) {
            float y = chorus_f32_run(sf, i == 0 ? 1.0f : 0.0f);
            if (fabsf(y) > 1e-4f) { lat = i; break; }
        }
        chorus_f32_init(sf, 0.8f, 3.0f, 15.0f, 0.5f);
        double t0 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_f[i] = chorus_f32_run(sf, sig[i]);
        double t1 = now_ns();
        chorus_q15_init(sq15, 0.8f, 3.0f, 15.0f, 0.5f);
        double t2 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_q[i] = chorus_q15_run(sq15, sq[i]);
        double t3 = now_ns();
        metrics[nm++] = (metric_t){"chorus", lat, (t1 - t0) / BENCH_LEN,
                                   (t3 - t2) / BENCH_LEN, sizeof(*sf), sizeof(*sq15)};
        free(yf); free(yq); free(sf); free(sq15);
    }

    /* -------------------------------------------------------------- reverb */
    {
        reverb_f32_t *sf = calloc(1, sizeof(*sf));
        reverb_q15_t *sq15 = calloc(1, sizeof(*sq15));
        reverb_f32_init(sf, 0.7f, 0.5f, 0.35f);
        reverb_q15_init(sq15, 0.7f, 0.5f, 0.35f);
        float *yf = malloc(SINE_LEN * sizeof(float));
        float *yq = malloc(SINE_LEN * sizeof(float));
        for (int i = 0; i < SINE_LEN; i++) {
            yf[i] = reverb_f32_run(sf, sine[i]);
            yq[i] = reverb_q15_run(sq15, (int16_t)lrintf(sine[i] * 32767.0f)) / 32768.0f;
        }
        dump_f32(dir, "reverb_sine_f32", yf, SINE_LEN);
        dump_f32(dir, "reverb_sine_q15", yq, SINE_LEN);
        reverb_f32_init(sf, 0.7f, 0.5f, 0.35f);
        float *yp = malloc(PLUCK_LEN * sizeof(float));
        for (int i = 0; i < PLUCK_LEN; i++) yp[i] = reverb_f32_run(sf, pluck[i]);
        dump_f32(dir, "reverb_pluck_f32", yp, PLUCK_LEN);
        free(yp);
        /* impulse response, fully wet: 3 s for RT60 / decay analysis */
        reverb_f32_init(sf, 0.7f, 0.5f, 1.0f);
        int ir_len = 144000;
        float *ir = malloc(ir_len * sizeof(float));
        int lat = 0;
        for (int i = 0; i < ir_len; i++) {
            ir[i] = reverb_f32_run(sf, i == 0 ? 1.0f : 0.0f);
            if (!lat && fabsf(ir[i]) > 1e-4f) lat = i;
        }
        dump_f32(dir, "reverb_ir_f32", ir, ir_len);
        free(ir);
        reverb_f32_init(sf, 0.7f, 0.5f, 0.35f);
        double t0 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_f[i] = reverb_f32_run(sf, sig[i]);
        double t1 = now_ns();
        reverb_q15_init(sq15, 0.7f, 0.5f, 0.35f);
        double t2 = now_ns();
        for (int i = 0; i < BENCH_LEN; i++) o_q[i] = reverb_q15_run(sq15, sq[i]);
        double t3 = now_ns();
        metrics[nm++] = (metric_t){"reverb", lat, (t1 - t0) / BENCH_LEN,
                                   (t3 - t2) / BENCH_LEN, sizeof(*sf), sizeof(*sq15)};
        free(yf); free(yq); free(sf); free(sq15);
    }

    /* ------------------------------------------------------------- metrics */
    char path[512];
    snprintf(path, sizeof(path), "%s/metrics.json", dir);
    FILE *f = fopen(path, "w");
    fprintf(f, "{\n  \"fs\": %d,\n  \"bench_samples\": %d,\n  \"effects\": [\n", DSP_FS, BENCH_LEN);
    for (int i = 0; i < nm; i++) {
        fprintf(f, "    {\"name\": \"%s\", \"latency_samples\": %d, "
                   "\"ns_per_sample_f32\": %.2f, \"ns_per_sample_q15\": %.2f, "
                   "\"state_bytes_f32\": %zu, \"state_bytes_q15\": %zu}%s\n",
                metrics[i].name, metrics[i].latency_samples,
                metrics[i].ns_f32, metrics[i].ns_q15,
                metrics[i].mem_f32, metrics[i].mem_q15,
                i < nm - 1 ? "," : "");
    }
    fprintf(f, "  ]\n}\n");
    fclose(f);

    for (int i = 0; i < nm; i++)
        printf("%-10s lat=%5d samp  f32=%7.1f ns/samp  q15=%7.1f ns/samp  mem=%zu/%zu B\n",
               metrics[i].name, metrics[i].latency_samples,
               metrics[i].ns_f32, metrics[i].ns_q15,
               metrics[i].mem_f32, metrics[i].mem_q15);

    free(sine); free(pluck); free(sig); free(o_f); free(o_q); free(sq);
    return 0;
}