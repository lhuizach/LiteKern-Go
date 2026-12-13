/* Camera: recording video. Each frame the live picture is drawn (the app's own canvas, upright, zoom and all);
 * each is copied to one of ENCODERS threads, which shrinks it to REC_W x REC_H and turns it into a JPEG; they
 * are added in order to an AVI in memory with the sound heard since the last one. One thread alone takes longer
 * for a picture than the live view does (74 ms on the phone), so every other picture was lost; two keep up.
 * The sound is the microphone at 48000 Hz taken down to 16000. If both are still busy when a picture is due, it
 * is dropped: the frame rate is worked out at the end from what was kept. */
#include "cam.h"
#include "mjpeg.h"
#include "sdk/audio.h"
#include "sdk/kern86.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REC_W_MAX 576                   /* the biggest video: rec_start() says which size */
#define REC_H_MAX 1024
#define REC_EVERY_MS 25                 /* every picture the sensor gives (30 a second), if an encoder is free */
#define REC_QUALITY 80
#define REC_MAX_BYTES (60u << 20)       /* the shell takes a file whole (Gallery reads up to 64 MB) */
#define REC_MAX_MS (180u * 1000)
#define MIC_RATE 48000
#define MIC_GAIN 5                      /* the phone's microphone records very quietly */
#define SOUND_RATE 16000
#define POP_SAMPLES (MIC_RATE / 5)      /* the microphone's first 200 ms is a pop: silence instead, so the sound stays in step */
#define JPEG_CAP (512u * 1024)
#define ENCODERS 3

struct slot {                           /* one picture on its way into the file */
    uint32_t *canvas, *small;           /* the picture as it came; at the video's size */
    uint8_t *jpg;
    size_t jlen;
    pthread_t th;
    volatile int done;
    uint32_t ms;                        /* how long it took, for the log */
};

static int map_w, map_h, xs[REC_W_MAX], xf[REC_W_MAX], ys[REC_H_MAX], yf[REC_H_MAX];    /* read by the threads */
static int rec_w, rec_h;                /* the video's size */

static struct {
    struct avi *avi;
    int active, mic, full;
    uint32_t t0, last, ended;
    struct slot slot[ENCODERS];
    int head, busy;                     /* the oldest slot in work, and how many are */
    uint32_t skipped;                   /* pictures dropped: both were busy */
    uint32_t *first;                    /* the first picture, for the thumbnail */
    int16_t *aud;
    int naud, acap;
    uint32_t enc_ms, enc_n;             /* for the log: time spent making pictures */
    int popped;                      /* raw microphone samples silenced so far */
    int phase, acc;                     /* the 3-to-1 averaging, carried between reads */
} R;

/* p to q, t of 256 of the way (each colour on its own). */
static inline uint32_t lerp(uint32_t p, uint32_t q, int t)
{
    uint32_t rb = (((p & 0xff00ff) * (uint32_t)(256 - t) + (q & 0xff00ff) * (uint32_t)t) >> 8) & 0xff00ff;
    uint32_t g = ((((p >> 8) & 255) * (uint32_t)(256 - t) + ((q >> 8) & 255) * (uint32_t)t) >> 8) & 255;
    return rb | (g << 8);
}

static void *encode_thread(void *arg)
{
    struct slot *s = arg;
    /* No setpriority: at the lowest priority the live picture's four threads left it too little time (half the pictures
     * were skipped). And no k86_ calls from here: they share the app's one connection with the main thread. */
    struct timespec ta, tb;
    clock_gettime(CLOCK_MONOTONIC, &ta);
    int same = map_w == rec_w && map_h == rec_h;
    for (int y = 0; !same && y < rec_h; y++) {   /* bilinear: the canvas a little bigger than the video */
        const uint32_t *r0 = s->canvas + (size_t)ys[y] * (size_t)map_w, *r1 = r0 + (ys[y] + 1 < map_h ? map_w : 0);
        for (int x = 0; x < rec_w; x++) {
            int sx = xs[x], sx1 = sx + 1 < map_w ? sx + 1 : sx;
            s->small[(size_t)y * (size_t)rec_w + (size_t)x] = lerp(lerp(r0[sx], r0[sx1], xf[x]), lerp(r1[sx], r1[sx1], xf[x]), yf[y]);
        }
    }
    s->jlen = mjpeg_encode(same ? s->canvas : s->small, rec_w, rec_h, rec_w, REC_QUALITY, s->jpg, JPEG_CAP);
    clock_gettime(CLOCK_MONOTONIC, &tb);
    s->ms = (uint32_t)((tb.tv_sec - ta.tv_sec) * 1000 + (tb.tv_nsec - ta.tv_nsec) / 1000000);
    s->done = 1;
    return 0;
}

static void release(void)
{
    for (int i = 0; i < ENCODERS; i++) {
        free(R.slot[i].canvas);
        free(R.slot[i].small);
        free(R.slot[i].jpg);
    }
    free(R.first);
    free(R.aud);
}

int rec_active(void)
{
    return R.active;
}

uint32_t rec_ms(void)
{
    return R.active ? k86_uptime_ms() - R.t0 : R.ended;
}

int rec_full(void)
{
    return R.full;
}

int rec_start(int w, int h)
{
    if (R.active)
        return 0;
    memset(&R, 0, sizeof(R));
    rec_w = w < REC_W_MAX ? w : REC_W_MAX;
    rec_h = h < REC_H_MAX ? h : REC_H_MAX;
    size_t bytes = (size_t)rec_w * (size_t)rec_h * 4;
    int ok = 1;
    for (int i = 0; i < ENCODERS; i++) {         /* canvas: made at the first picture, when its size is known */
        R.slot[i].small = malloc(bytes);
        R.slot[i].jpg = malloc(JPEG_CAP);
        ok = ok && R.slot[i].small && R.slot[i].jpg;
    }
    R.first = malloc(bytes);
    map_w = map_h = 0;
    R.acap = SOUND_RATE;
    R.aud = malloc((size_t)R.acap * sizeof(int16_t));
    R.mic = k86_mic_open(MIC_RATE) == 0;
    R.avi = (ok && R.first && R.aud) ? avi_begin(rec_w, rec_h, R.mic ? SOUND_RATE : 0, REC_MAX_BYTES) : 0;
    if (!R.avi) {
        if (R.mic)
            k86_mic_close();
        release();
        memset(&R, 0, sizeof(R));
        return -1;
    }
    R.t0 = k86_uptime_ms();
    R.last = R.t0 - REC_EVERY_MS;
    R.active = 1;
    k86_logf("camera: recording %dx%d, sound %s", (uint32_t)rec_w, (uint32_t)rec_h, R.mic ? "on" : "off");
    return 0;
}

static void take_sound(void)
{
    int16_t raw[2400];
    int n;
    if (!R.mic)
        return;
    while ((n = k86_mic_read(raw, 2400)) > 0) {
        for (int i = 0; i < n; i++) {
            int s = raw[i];
            if (R.popped < POP_SAMPLES) {
                R.popped++;
                s = 0;
            }
            R.acc += s;
            if (++R.phase == 3) {
                if (R.naud < R.acap) {
                    int v = R.acc * MIC_GAIN / 3;       /* the microphone is quiet: louder, kept from wrapping */
                    R.aud[R.naud++] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
                }
                R.phase = 0;
                R.acc = 0;
            }
        }
    }
}

/* The oldest picture in work goes into the file, with the sound that came before it (waits for it). */
static void collect(void)
{
    struct slot *s = &R.slot[R.head];
    pthread_join(s->th, 0);
    R.head = (R.head + 1) % ENCODERS;
    R.busy--;
    R.enc_ms += s->ms;
    R.enc_n++;
    if (!s->jlen)
        return;
    if (!avi_frames(R.avi))
        memcpy(R.first, map_w == rec_w && map_h == rec_h ? s->canvas : s->small, (size_t)rec_w * (size_t)rec_h * 4);
    if (avi_add_audio(R.avi, R.aud, R.naud) || avi_add_video(R.avi, s->jpg, s->jlen))
        R.full = 1;
    R.naud = 0;
}

void rec_frame(const uint32_t *px, int w, int h, int stride)
{
    if (!R.active)
        return;
    take_sound();
    while (R.busy && R.slot[R.head].done)
        collect();
    uint32_t now = k86_uptime_ms();
    if (now - R.last < REC_EVERY_MS || R.full)
        return;
    if (R.busy == ENCODERS) {
        R.skipped++;
        return;
    }
    R.last = now;
    if (map_w != w || map_h != h) {              /* where each output column and row is in the canvas, 8.8 */
        while (R.busy)
            collect();
        for (int i = 0; i < ENCODERS; i++) {
            free(R.slot[i].canvas);
            R.slot[i].canvas = malloc((size_t)w * (size_t)h * 4);
            if (!R.slot[i].canvas)
                return;
        }
        for (int x = 0; x < rec_w; x++) {
            int p = (int)((int64_t)x * (w - 1) * 256 / (rec_w - 1));
            xs[x] = p >> 8;
            xf[x] = p & 255;
        }
        for (int y = 0; y < rec_h; y++) {
            int p = (int)((int64_t)y * (h - 1) * 256 / (rec_h - 1));
            ys[y] = p >> 8;
            yf[y] = p & 255;
        }
        map_w = w;
        map_h = h;
    }
    struct slot *s = &R.slot[(R.head + R.busy) % ENCODERS];
    for (int y = 0; y < h; y++)                  /* a copy: the canvas is drawn on again straight away */
        memcpy(s->canvas + (size_t)y * (size_t)w, px + (size_t)y * (size_t)stride, (size_t)w * 4);
    s->done = 0;
    if (pthread_create(&s->th, 0, encode_thread, s) == 0)
        R.busy++;
}

int rec_stop(char *name)
{
    int err = -1;
    if (!R.active)
        return -1;
    take_sound();
    while (R.busy)
        collect();
    R.ended = k86_uptime_ms() - R.t0;
    R.active = 0;
    if (R.mic)
        k86_mic_close();
    int frames = avi_frames(R.avi);
    k86_logf("camera: recorded %d pictures in %u ms, %u bytes", (uint32_t)frames, R.ended, (uint32_t)avi_size(R.avi));
    k86_logf("camera: %u ms to make each picture, %u skipped", R.enc_n ? R.enc_ms / R.enc_n : 0u, R.skipped);
    size_t len = 0;
    uint8_t *file = avi_finish(R.avi, R.ended, &len);
    R.avi = 0;
    if (file) {
        err = video_save(file, len, R.first, rec_w, rec_h, name);
        free(file);
    }
    release();
    memset(R.slot, 0, sizeof(R.slot));
    R.first = 0;
    R.aud = 0;
    return err;
}
