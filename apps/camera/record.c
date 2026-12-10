/* Camera: recording video. Each frame the live picture is drawn (the app's own canvas, upright, zoom and all);
 * every REC_EVERY_MS one is shrunk to REC_W x REC_H, turned into a JPEG on a thread of its own at a low priority
 * (the live picture comes first), and added to an AVI in memory with the sound heard since the last one.
 * The sound is the microphone at 48000 Hz taken down to 16000. If the thread is still busy when the next frame
 * is due, that frame is dropped: the frame rate is worked out at the end from what was kept. */
#include "cam.h"
#include "mjpeg.h"
#include "sdk/audio.h"
#include "sdk/kern86.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>

#define REC_W 576
#define REC_H 1024
#define REC_EVERY_MS 33                 /* every picture the preview makes (it's slower than this), if the encoder is free */
#define REC_QUALITY 80
#define REC_MAX_BYTES (60u << 20)       /* the shell takes a file whole (Gallery reads up to 64 MB) */
#define REC_MAX_MS (180u * 1000)
#define MIC_RATE 48000
#define MIC_GAIN 5                      /* the phone's microphone records very quietly */
#define SOUND_RATE 16000
#define POP_SAMPLES (MIC_RATE / 5)      /* the microphone's first 200 ms is a pop: silence instead, so the sound stays in step */
#define JPEG_CAP (512u * 1024)

static struct {
    struct avi *avi;
    int active, mic, full;
    uint32_t t0, last, ended;
    uint32_t *small, *first;            /* the frame being made / the first one, for the thumbnail */
    uint8_t *jpg;
    size_t jlen;
    pthread_t th;
    int running;
    volatile int done;
    int16_t *aud;
    int naud, acap;
    uint32_t enc_ms, enc_n;             /* for the log: time spent making pictures */
    int popped;                      /* raw microphone samples silenced so far */
    int phase, acc;                     /* the 3-to-1 averaging, carried between reads */
} R;

static void *encode_thread(void *arg)
{
    (void)arg;
    /* No setpriority: at the lowest priority the live picture's four threads left it too little time (half the pictures
     * were skipped). And no k86_ calls from here: they share the app's one connection with the main thread. */
    struct timespec ta, tb;
    clock_gettime(CLOCK_MONOTONIC, &ta);
    R.jlen = mjpeg_encode(R.small, REC_W, REC_H, REC_W, REC_QUALITY, R.jpg, JPEG_CAP);
    clock_gettime(CLOCK_MONOTONIC, &tb);
    R.enc_ms += (uint32_t)((tb.tv_sec - ta.tv_sec) * 1000 + (tb.tv_nsec - ta.tv_nsec) / 1000000);
    R.enc_n++;
    R.done = 1;
    return 0;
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

int rec_start(void)
{
    if (R.active)
        return 0;
    memset(&R, 0, sizeof(R));
    R.small = malloc((size_t)REC_W * REC_H * 4);
    R.first = malloc((size_t)REC_W * REC_H * 4);
    R.jpg = malloc(JPEG_CAP);
    R.acap = SOUND_RATE;
    R.aud = malloc((size_t)R.acap * sizeof(int16_t));
    R.mic = k86_mic_open(MIC_RATE) == 0;
    R.avi = (R.small && R.first && R.jpg && R.aud) ? avi_begin(REC_W, REC_H, R.mic ? SOUND_RATE : 0, REC_MAX_BYTES) : 0;
    if (!R.avi) {
        if (R.mic)
            k86_mic_close();
        free(R.small);
        free(R.first);
        free(R.jpg);
        free(R.aud);
        memset(&R, 0, sizeof(R));
        return -1;
    }
    R.t0 = k86_uptime_ms();
    R.last = R.t0 - REC_EVERY_MS;
    R.active = 1;
    k86_logf("camera: recording %dx%d, sound %s", (uint32_t)REC_W, (uint32_t)REC_H, R.mic ? "on" : "off");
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

/* The finished picture goes into the file, with the sound that came before it. */
static void collect(void)
{
    pthread_join(R.th, 0);
    R.running = 0;
    if (R.jlen) {
        if (avi_add_audio(R.avi, R.aud, R.naud) || avi_add_video(R.avi, R.jpg, R.jlen))
            R.full = 1;
        R.naud = 0;
    }
}

/* p to q, t of 256 of the way (each colour on its own). */
static inline uint32_t lerp(uint32_t p, uint32_t q, int t)
{
    uint32_t rb = (((p & 0xff00ff) * (uint32_t)(256 - t) + (q & 0xff00ff) * (uint32_t)t) >> 8) & 0xff00ff;
    uint32_t g = ((((p >> 8) & 255) * (uint32_t)(256 - t) + ((q >> 8) & 255) * (uint32_t)t) >> 8) & 255;
    return rb | (g << 8);
}

void rec_frame(const uint32_t *px, int w, int h, int stride)
{
    if (!R.active)
        return;
    take_sound();
    if (R.running && R.done)
        collect();
    uint32_t now = k86_uptime_ms();
    if (R.running || now - R.last < REC_EVERY_MS || R.full)
        return;
    R.last = now;
    static int map_w, map_h, xs[REC_W], xf[REC_W], ys[REC_H], yf[REC_H];
    if (map_w != w || map_h != h) {              /* where each output column and row is in the canvas, 8.8 */
        for (int x = 0; x < REC_W; x++) {
            int p = (int)((int64_t)x * (w - 1) * 256 / (REC_W - 1));
            xs[x] = p >> 8;
            xf[x] = p & 255;
        }
        for (int y = 0; y < REC_H; y++) {
            int p = (int)((int64_t)y * (h - 1) * 256 / (REC_H - 1));
            ys[y] = p >> 8;
            yf[y] = p & 255;
        }
        map_w = w;
        map_h = h;
    }
    for (int y = 0; y < REC_H; y++) {            /* bilinear: the canvas a little bigger than the video */
        const uint32_t *r0 = px + (size_t)ys[y] * (size_t)stride, *r1 = r0 + (ys[y] + 1 < h ? stride : 0);
        for (int x = 0; x < REC_W; x++) {
            int sx = xs[x], sx1 = sx + 1 < w ? sx + 1 : sx;
            R.small[(size_t)y * REC_W + (size_t)x] = lerp(lerp(r0[sx], r0[sx1], xf[x]), lerp(r1[sx], r1[sx1], xf[x]), yf[y]);
        }
    }
    if (!avi_frames(R.avi))
        memcpy(R.first, R.small, (size_t)REC_W * REC_H * 4);
    R.done = 0;
    R.running = pthread_create(&R.th, 0, encode_thread, 0) == 0;
}

int rec_stop(char *name)
{
    int err = -1;
    if (!R.active)
        return -1;
    take_sound();
    if (R.running)
        collect();
    R.ended = k86_uptime_ms() - R.t0;
    R.active = 0;
    if (R.mic)
        k86_mic_close();
    int frames = avi_frames(R.avi);
    k86_logf("camera: recorded %d pictures in %u ms, %u bytes", (uint32_t)frames, R.ended, (uint32_t)avi_size(R.avi));
    k86_logf("camera: %u ms to make each picture", R.enc_n ? R.enc_ms / R.enc_n : 0u);
    size_t len = 0;
    uint8_t *file = avi_finish(R.avi, R.ended, &len);
    R.avi = 0;
    if (file) {
        err = video_save(file, len, R.first, REC_W, REC_H, name);
        free(file);
    }
    free(R.small);
    free(R.first);
    free(R.jpg);
    free(R.aud);
    R.small = R.first = 0;
    R.jpg = 0;
    R.aud = 0;
    return err;
}
