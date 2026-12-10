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
#include <sys/resource.h>

#define REC_W 576
#define REC_H 1024
#define REC_EVERY_MS 66                 /* 15 pictures a second at best */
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
    setpriority(PRIO_PROCESS, 0, 10);
    uint32_t t0 = k86_uptime_ms();
    R.jlen = mjpeg_encode(R.small, REC_W, REC_H, REC_W, REC_QUALITY, R.jpg, JPEG_CAP);
    R.enc_ms += k86_uptime_ms() - t0;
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
    R.last = now - R.last > 3 * REC_EVERY_MS ? now : R.last + REC_EVERY_MS;
    for (int y = 0; y < REC_H; y++) {            /* 2 x 2 into 1: the canvas is a bit bigger than the video */
        int sy = y * h / REC_H;
        const uint32_t *r0 = px + (size_t)sy * (size_t)stride, *r1 = r0 + (sy + 1 < h ? stride : 0);
        for (int x = 0; x < REC_W; x++) {
            int sx = x * w / REC_W, sx1 = sx + 1 < w ? sx + 1 : sx;
            uint32_t a = r0[sx], b = r0[sx1], c = r1[sx], d = r1[sx1];
            uint32_t rb = (((a & 0xff00ff) + (b & 0xff00ff) + (c & 0xff00ff) + (d & 0xff00ff)) >> 2) & 0xff00ff;
            uint32_t g = ((((a >> 8) & 255) + ((b >> 8) & 255) + ((c >> 8) & 255) + ((d >> 8) & 255)) >> 2) & 255;
            R.small[(size_t)y * REC_W + (size_t)x] = rb | (g << 8);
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
    k86_logf("camera: recorded %d pictures in %u ms, %u bytes, %u ms to make each", (uint32_t)frames, R.ended, (uint32_t)avi_size(R.avi),
             R.enc_n ? R.enc_ms / R.enc_n : 0u);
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
