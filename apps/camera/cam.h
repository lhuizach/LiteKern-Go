/* Camera: the rear sensor through V4L2 (cam.c) and turning its raw frames into
 * pictures (photo.c). Frames are 1280x720 packed RAW10, red first. */
#ifndef CAMERA_CAM_H
#define CAMERA_CAM_H

#include <stddef.h>
#include <stdint.h>

#define CAM_W 1280
#define CAM_H 720
/* The photo mode: the same window of the sensor as the live picture, with every 2 x 2 of
 * its pixels as they are (4160x2340; cam.c falls back to 2080x1170, 2 x 2 made one). */
#define STILL_W 4160
#define STILL_H 2340
#define CAM_BLACK 64
#define CAM_WHITE 1023

/* Starts streaming. 0, or -1 if there's no camera. */
int cam_open(void);
void cam_close(void);
void cam_pause(void);              /* stop the sensor while the app isn't in front */
int cam_resume(void);              /* and start it again (0 = ok) */
/* The newest frame not yet seen, or NULL; give it back with cam_release(). */
const uint8_t *cam_next(int *slot);
void cam_release(int slot);
int cam_stride(void);
/* The front camera (Samsung S5K5E3YX): cam_front() says which one is in use, cam_switch() goes to the other
 * (0 when it streams, -1 if it wouldn't come up: the first is back). Its frames come out as the rear's kind. */
int cam_front(void);
int cam_switch(void);
/* A photo-sized frame (see cam.c); free() it. w, h and row_bytes say its size; settled() is called
 * once the photo mode is streaming, to put the lens back. NULL if it didn't work. */
uint8_t *cam_still(int *w, int *h, int *row_bytes, void (*settled)(void));
/* One step of auto-exposure from this frame. */
void cam_expose(const uint8_t *frame);
/* Brighter or darker than auto-exposure would make it: -100 (a quarter) .. 0 .. 100 (four times). */
void cam_bias(int step);

/* The white balance, 8.8 fixed point, from a frame. */
void photo_balance(const uint8_t *frame, int *red, int *blue);
/* A picture from a frame of w x h pixels and rows `stride` bytes apart, upright, as a PNG in
 * Pictures/Camera. Its name goes in name (64 bytes). 0, or -1. */
int photo_save(const uint8_t *frame, int w, int h, int stride, int red, int blue, char *name);

/* zoom 1, 2, 3 or 4 takes the middle of the frame: that part, as it is, is the picture. */
/* The same, in the background: photo_encode_start() takes a malloc'd frame (it frees it) and
 * begins at once, on a thread of its own and at a low priority; photo_encode_done() says when the
 * picture's made; photo_encode_finish() (from the app's own thread: it talks to the shell) waits
 * if need be, saves it and the thumbnail, and puts the name in name (64 bytes). 0, or -1. */
struct photo_job;
struct photo_job *photo_encode_start(uint8_t *frame, int w, int h, int stride, int red, int blue, int zoom);
int photo_encode_done(const struct photo_job *job);
int photo_encode_finish(struct photo_job *job, char *name);
/* The last photo's little picture (THUMB x THUMB, 0x00RRGGBB), kept next to the
 * photos. 1 if there is one. */
#define THUMB 104
int photo_thumb(uint32_t *out);
/* A recorded video (an AVI, len bytes) into Pictures/Camera, named VID-date-time.avi in name (64 bytes);
 * rgb, w x h, is a frame of it for the thumbnail. 0, or -1. */
int video_save(const uint8_t *avi, size_t len, const uint32_t *rgb, int w, int h, char *name);

/* Video (record.c): rec_start() begins one (-1 if it can't); rec_frame() is called each time the live picture has
 * been drawn into px (w x h, rows `stride` pixels apart) and takes the frames and the sound; rec_stop() ends it
 * and saves it to Pictures/Camera, the name in name (64 bytes): 0, or -1 (nothing recorded, or no room). */
int rec_start(int w, int h);      /* the video's size; a bigger live picture is shrunk to it */
int rec_active(void);
uint32_t rec_ms(void);             /* how long it's been going (after the end: how long it was) */
int rec_full(void);                /* the file's reached its size limit: time to stop */
void rec_frame(const uint32_t *px, int w, int h, int stride);
int rec_stop(char *name);

/* The lens (focus.c): focus_open() is -1 if there's no motor. focus_at() starts a
 * sweep, sharpening around that point of the sensor's picture; focus_frame() each
 * frame moves it along; focus_active() while one runs. */
int focus_open(void);
void focus_close(void);
void focus_at(int x, int y);
int focus_active(void);
void focus_restore(void);          /* the lens back where it was, after the stream restarted */
void focus_frame(const uint8_t *frame);

/* The preview: frame rotated upright, 2 screen pixels to a Bayer cell, filling
 * out (0x00RRGGBB, w x h, rows `stride` pixels apart) from the middle. */
void photo_preview(const uint8_t *frame, int red, int blue, uint32_t *out, int w, int h, int stride);
/* The same picture as a view_w x view_h preview shows, drawn w x h (Camera's Smooth video). */
void photo_preview_sized(const uint8_t *frame, int red, int blue, uint32_t *out, int w, int h, int stride,
                         int view_w, int view_h);
/* The preview's zoom: 1 (all of it) to 4 (the middle quarter across). photo_screen_to_sensor() says where a
 * point of the screen is on the sensor, as the preview was last drawn. */
void photo_zoom_set(int zoom);
void photo_screen_to_sensor(int sx, int sy, int *x, int *y);

#endif
