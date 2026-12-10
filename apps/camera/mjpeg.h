/* Camera: video as Motion JPEG in an AVI file (plays on a PC as it is). Each frame is a baseline JPEG
 * (mjpeg_encode), the sound is 16 bit mono PCM, and the whole file is built in memory (the shell's
 * file calls take a file whole) and written once. */
#ifndef CAMERA_MJPEG_H
#define CAMERA_MJPEG_H

#include <stddef.h>
#include <stdint.h>

/* One picture (0x00RRGGBB, w x h, rows `stride` pixels apart) as a baseline JPEG, 4:2:0, into out
 * (cap bytes). Quality 1 to 100. The length, or 0 if it didn't fit. */
size_t mjpeg_encode(const uint32_t *rgb, int w, int h, int stride, int quality, uint8_t *out, size_t cap);

/* An AVI being built. */
struct avi;
/* w x h video; audio_rate Hz mono (0: no sound). max_bytes stops it growing past that. */
struct avi *avi_begin(int w, int h, int audio_rate, size_t max_bytes);
/* Sound heard since the last picture, then a picture. Both 0 on success, -1 if the file is full (or no memory). */
int avi_add_audio(struct avi *a, const int16_t *pcm, int samples);
int avi_add_video(struct avi *a, const uint8_t *jpeg, size_t len);
int avi_frames(const struct avi *a);
size_t avi_size(const struct avi *a);
/* Ends the file at `ms` long (the frame rate is worked out from it). The bytes (free() them), their
 * length in *len, or NULL (nothing recorded). The avi is freed. */
uint8_t *avi_finish(struct avi *a, uint32_t ms, size_t *len);
void avi_abort(struct avi *a);

#endif
