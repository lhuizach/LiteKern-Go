/* Music: plays the .wav and .mp3 files in the music folder, /extras/music on the phone (the big storage
 * area; copy files there over ssh for now). A list of tracks, and below it the player: the title,
 * the time, a bar to tap or drag to seek, Previous / Play-Pause / Next. The next track starts by itself.
 * A tap on the player opens the whole-screen one: the song's picture, shuffle and repeat (swipe down or
 * Back to leave; swipe the picture sideways for the next song). Pictures: art.h.
 *
 * The sound goes out through sdk/audio.h (the loudspeaker, or the headphones when they're in),
 * at the volume of the volume keys. It keeps playing when you go to another app.
 *
 * .wav (8 or 16 bit, mono or stereo, any rate) and .mp3 (minimp3, third_party/minimp3); everything is
 * resampled to 48 kHz here. A track is read from the file as it plays, so it can be any length. An MP3 is
 * decoded a frame at a time; its length is estimated from the bit rate. No malloc. */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include "kernel/text.h"
#include "kernel/theme.h"
#include "kernel/widget.h"
#include "sdk/audio.h"
#include "sdk/kern86.h"
#include "sdk/ui.h"
#include "apps/music/art.h"
#include "apps/music/mp3dec.h"
#include "apps/music/online.h"

#define MAX_TRACKS 128
#define MUSIC_DIR "/extras/music"
#define RBUF_FRAMES 8192                        /* source frames read from the file at a time */
#define OUT_RATE 48000
#define CHUNK 1024                              /* frames made at a time */
#define CARD_H 340                              /* the player's card, at the bottom */
#define PLAYER_H (CARD_H + 48)                  /* and the room round it */

static struct k86_window win;
static struct gfx_surface whole, canvas;        /* the window; what's under the bar */
static const char *folder = MUSIC_DIR;

struct track {
    char name[K86_NAME_MAX];
    uint32_t size;
};
static struct track files[MAX_TRACKS + 1];      /* the last is the song that's streaming (the Online tab) */
#define STREAM_SLOT MAX_TRACKS
#define STREAM_FILE "/dev/shm/lkx-music-stream.mp3"          /* the .wav files, sorted */
static int ntracks;
static int view;                                /* 0: the files, 1: the Online tab */
static pid_t dl_pid;                            /* the helper downloading the streaming song, or 0 */
static int stream_state;                        /* 0 none, 1 getting the first part, 2 playing it */
static int stream_done, stream_stalled, stream_final;
static long stall_size;
static struct online_pick stream_pick;
static int mp3_starved;                         /* the next part of the streaming song hasn't come yet */
static int mp3_kbps;
static void stream_kill(void);

/* Pictures: a small one for each song's row, and the big one for the whole-screen player. */
#define THUMB 72
#define ART_MAX 624
#define ART_FILE "/dev/shm/lkx-music-art"                /* a streaming song's picture */
static uint32_t thumbs[MAX_TRACKS + 1][THUMB * THUMB];   /* the last is the streaming song's */
static int thumb_next;                          /* songs before this have their real picture and artist */
static uint32_t big[ART_MAX * ART_MAX];
static int big_side, big_for = -1;              /* what `big` holds (-1: load it again) */
static uint32_t big_tint;
static struct art_tags now_tags;                /* the loaded song's artist and album */
static pid_t art_pid;                           /* the helper downloading a picture */
static int full;                                /* the whole-screen player is open */
static int shuffle, repeat = 1;                 /* repeat: 0 off, 1 all, 2 this one */
static int history[32], nhistory;               /* what shuffle played before, for Previous */
static int run_count;                           /* songs shuffle has played, for repeat off */
static struct ui_list page_list;                /* the tabs, and the library under them */
static int page_h;                              /* the page above the player */
static int selected = -1;                       /* the song last picked in the library */
static char titles[MAX_TRACKS][K86_NAME_MAX], sizes[MAX_TRACKS][16], artists[MAX_TRACKS][64];

/* The track that's loaded (-1: none) and where it is. */
static int cur = -1;
static FILE *fp;                                /* the open file */
static uint32_t data_off, pcm_bytes, nframes, src_rate;
static int src_channels, src_bits;
static uint64_t pos;                            /* the next source frame to make, 32.32 */
static uint64_t step;                           /* source frames per output frame, 32.32 */
static int playing, draining;
static char note[64];                           /* "Can't play this" and the like, or empty */

static int scrubbing, scrub_x;                  /* the finger on the bar */
static uint32_t shown_sec = ~0u;                /* the second the player shows */

/* --- the folder ------------------------------------------------------------------------------- */

static int ends_audio(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && (!strcasecmp(n + l - 4, ".wav") || !strcasecmp(n + l - 4, ".mp3"));
}

static void title_of(int i, char *out, int max);

static void song_path(int i, char *out, int max)
{
    snprintf(out, (size_t)max, "%s/%s", folder, files[i].name);
}

static void scan(void)
{
    ntracks = 0;
    mkdir(folder, 0755);
    DIR *d = opendir(folder);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) && ntracks < MAX_TRACKS) {
            if (e->d_name[0] == '.' || !ends_audio(e->d_name) || strlen(e->d_name) >= K86_NAME_MAX)
                continue;
            char path[K86_PATH_MAX + K86_NAME_MAX + 8];
            struct stat st;
            snprintf(path, sizeof(path), "%s/%s", folder, e->d_name);
            if (stat(path, &st) || !S_ISREG(st.st_mode))
                continue;
            snprintf(files[ntracks].name, sizeof(files[ntracks].name), "%s", e->d_name);
            files[ntracks].size = st.st_size > 0xffffffffll ? 0xffffffffu : (uint32_t)st.st_size;
            ntracks++;
        }
        closedir(d);
    }
    for (int i = 1; i < ntracks; i++) {         /* by name */
        struct track t = files[i];
        int j = i;
        while (j > 0 && strcasecmp(files[j - 1].name, t.name) > 0) {
            files[j] = files[j - 1];
            j--;
        }
        files[j] = t;
    }
    if (fp) {
        fclose(fp);
        fp = 0;
    }
    cur = -1;
    selected = -1;
    playing = draining = 0;
    for (int i = 0; i < ntracks; i++) {         /* what the rows say */
        title_of(i, titles[i], K86_NAME_MAX);
        snprintf(sizes[i], sizeof(sizes[i]), "%u MB", (unsigned)((files[i].size + 524288) / 1048576));
        art_placeholder(titles[i], thumbs[i], THUMB);
        artists[i][0] = '\0';
    }
    thumb_next = 0;                             /* the real pictures come one a tick */
    big_for = -1;
    nhistory = 0;
}

/* "Some Song.wav" -> "Some Song" */
static void title_of(int i, char *out, int max)
{
    size_t l = strnlen(files[i].name, sizeof(files[i].name) - 1);
    if (l >= (size_t)max)
        l = (size_t)max - 1;
    memcpy(out, files[i].name, l);
    out[l] = '\0';
    if (l > 4)
        out[l - 4] = '\0';
}

/* --- a WAV file ------------------------------------------------------------------------------- */

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t le16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

/* Reads the header of the open file: the format, where the sound data starts, and how long it is. */
static int parse_wav(FILE *f, uint32_t size)
{
    uint8_t h[12];
    if (size < 44 || fseek(f, 0, SEEK_SET) || fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
        return -1;
    uint32_t off = 12;
    int have_fmt = 0;
    while ((uint64_t)off + 8 <= size) {
        uint8_t ch[8];
        if (fseek(f, (long)off, SEEK_SET) || fread(ch, 1, 8, f) != 8)
            return -1;
        uint32_t len = le32(ch + 4);
        if (!memcmp(ch, "fmt ", 4) && len >= 16) {
            uint8_t b[28];
            uint32_t n = len < sizeof(b) ? len : (uint32_t)sizeof(b);
            if (fread(b, 1, n, f) != n)
                return -1;
            uint32_t tag = le16(b);
            src_channels = (int)le16(b + 2);
            src_rate = le32(b + 4);
            src_bits = (int)le16(b + 14);
            if (tag == 0xFFFE && n >= 26)
                tag = le16(b + 24);             /* extensible: the real format code */
            if (tag != 1)
                return -2;                      /* not plain PCM */
            have_fmt = 1;
        } else if (!memcmp(ch, "data", 4)) {
            if (!have_fmt)
                return -1;
            if ((uint64_t)off + 8 + len > size)
                len = size - off - 8;           /* a header that claims more than there is */
            if ((src_channels != 1 && src_channels != 2) || (src_bits != 8 && src_bits != 16) ||
                src_rate < 8000 || src_rate > 96000)
                return -2;
            data_off = off + 8;
            pcm_bytes = len;
            nframes = len / (uint32_t)(src_channels * src_bits / 8);
            return nframes ? 0 : -1;
        }
        off += 8 + len + (len & 1);
    }
    return -1;
}

/* The file is read in blocks of RBUF_FRAMES frames; a frame outside the block in memory fetches the block it's in. */
static uint8_t rbuf[RBUF_FRAMES * 4];
static uint32_t rb_first, rb_count;

static void fill(uint32_t i)
{
    int fsz = src_channels * src_bits / 8;
    uint32_t n = nframes - i < RBUF_FRAMES ? nframes - i : RBUF_FRAMES;
    rb_count = 0;
    if (fseek(fp, (long)(data_off + (uint64_t)i * (uint64_t)fsz), SEEK_SET))
        return;
    rb_first = i;
    rb_count = (uint32_t)fread(rbuf, (size_t)fsz, n, fp);
}

/* One source frame as 16-bit left and right. */
static void wav_frame_at(uint32_t i, int *l, int *r)
{
    if (i < rb_first || i >= rb_first + rb_count) {
        fill(i);
        if (i < rb_first || i >= rb_first + rb_count) {        /* the file is shorter than it says */
            *l = *r = 0;
            return;
        }
    }
    if (src_bits == 16) {
        const uint8_t *p = rbuf + (size_t)(i - rb_first) * (size_t)src_channels * 2;
        *l = (int16_t)le16(p);
        *r = src_channels == 2 ? (int16_t)le16(p + 2) : *l;
    } else {
        const uint8_t *p = rbuf + (size_t)(i - rb_first) * (size_t)src_channels;
        *l = (p[0] - 128) << 8;
        *r = src_channels == 2 ? (p[1] - 128) << 8 : *l;
    }
}

/* --- an MP3 file ------------------------------------------------------------------------------ */
/* Decoded a frame at a time into a small window of source frames, read forward as the track plays.
 * The length is worked out from the first frame's bit rate (a constant-rate file is exact, a
 * variable-rate one is a little off), and a seek goes to the same share of the file. */

#define MP3_WIN (MP3_FRAME_MAX * 4)
static int is_mp3;
static uint32_t mp3_start;                      /* where the sound starts in the file (after any ID3 tag) */
static uint32_t mp3_bytes;                      /* the sound's bytes */
static uint8_t mp3_in[16384];                   /* the file as it's read */
static int mp3_in_pos, mp3_in_len, mp3_eof;
static int16_t mp3_win[MP3_WIN * 2];
static uint32_t mp3_first;                      /* the source frame the window starts at */
static int mp3_count;                           /* frames in the window */

static int mp3_refill(void)
{
    if (mp3_eof)
        return 0;
    if (mp3_in_pos > 0) {
        memmove(mp3_in, mp3_in + mp3_in_pos, (size_t)(mp3_in_len - mp3_in_pos));
        mp3_in_len -= mp3_in_pos;
        mp3_in_pos = 0;
    }
    size_t got = fread(mp3_in + mp3_in_len, 1, sizeof(mp3_in) - (size_t)mp3_in_len, fp);
    if (got == 0) {
        if (cur == STREAM_SLOT && !stream_done) {       /* more is on its way */
            clearerr(fp);
            return 0;
        }
        mp3_eof = 1;
    }
    mp3_in_len += (int)got;
    return (int)got;
}

/* Decodes the next frame and adds it to the window (the oldest frames drop off). 0 at the end. */
static int mp3_next(void)
{
    static int16_t pcm[MP3_FRAME_MAX * 2];
    for (int tries = 0; tries < 64; tries++) {
        if (mp3_in_len - mp3_in_pos < 4096 && !mp3_eof)
            mp3_refill();
        if (mp3_in_len - mp3_in_pos <= 4)
            return 0;
        struct mp3_info mi;
        int n = mp3_frame(mp3_in + mp3_in_pos, mp3_in_len - mp3_in_pos, pcm, &mi);
        if (mi.used <= 0)
            return 0;                           /* nothing that looks like a frame left */
        mp3_in_pos += mi.used;
        if (n <= 0)
            continue;                           /* a tag or junk, skipped */
        if (mi.channels == 1)                   /* the window is always stereo */
            for (int i = n - 1; i >= 0; i--)
                pcm[i * 2] = pcm[i * 2 + 1] = pcm[i];
        int drop = mp3_count + n - MP3_WIN;
        if (drop > 0) {
            memmove(mp3_win, mp3_win + drop * 2, (size_t)(mp3_count - drop) * 4);
            mp3_count -= drop;
            mp3_first += (uint32_t)drop;
        }
        memcpy(mp3_win + mp3_count * 2, pcm, (size_t)n * 4);
        mp3_count += n;
        return 1;
    }
    return 0;
}

/* The file's first frame gives the format; the ID3 tag in front is skipped. */
static int parse_mp3(FILE *f, uint32_t size)
{
    uint8_t h[10];
    mp3_start = 0;
    if (fseek(f, 0, SEEK_SET) || fread(h, 1, 10, f) != 10)
        return -1;
    if (!memcmp(h, "ID3", 3))
        mp3_start = 10 + ((uint32_t)(h[6] & 0x7f) << 21 | (uint32_t)(h[7] & 0x7f) << 14 |
                          (uint32_t)(h[8] & 0x7f) << 7 | (uint32_t)(h[9] & 0x7f));
    if (mp3_start >= size)
        return -1;
    mp3_bytes = size - mp3_start;
    mp3_reset();
    is_mp3 = 1;
    mp3_in_pos = mp3_in_len = mp3_eof = 0;
    mp3_count = 0;
    mp3_first = 0;
    if (fseek(f, (long)mp3_start, SEEK_SET))
        return -1;
    /* decode one frame to learn the format and bit rate */
    static int16_t pcm[MP3_FRAME_MAX * 2];
    struct mp3_info mi = { 0, 0, 0, 0 };
    for (int tries = 0; tries < 64; tries++) {
        if (mp3_in_len - mp3_in_pos < 4096 && !mp3_eof)
            mp3_refill();
        if (mp3_in_len - mp3_in_pos <= 4)
            return -1;
        int n = mp3_frame(mp3_in + mp3_in_pos, mp3_in_len - mp3_in_pos, pcm, &mi);
        if (mi.used <= 0)
            return -1;
        mp3_in_pos += mi.used;
        if (n > 0)
            break;
        mi.hz = 0;
    }
    if (mi.hz < 8000 || mi.hz > 48000 || mi.kbps <= 0 || (mi.channels != 1 && mi.channels != 2))
        return -2;
    src_rate = (uint32_t)mi.hz;
    mp3_kbps = mi.kbps;
    src_channels = mi.channels;
    src_bits = 16;
    nframes = (uint32_t)((uint64_t)mp3_bytes * 8 * src_rate / ((uint64_t)mi.kbps * 1000));
    /* start over, so the first frame is played too */
    mp3_reset();
    mp3_in_pos = mp3_in_len = mp3_eof = 0;
    mp3_count = 0;
    mp3_first = 0;
    fseek(f, (long)mp3_start, SEEK_SET);
    return nframes ? 0 : -1;
}

static void mp3_frame_at(uint32_t i, int *l, int *r)
{
    if (i < mp3_first || i >= mp3_first + (uint32_t)mp3_count + 44100) {   /* a seek: the same share of the file */
        uint64_t off = (uint64_t)mp3_bytes * i / (nframes ? nframes : 1);
        mp3_reset();
        mp3_in_pos = mp3_in_len = mp3_eof = 0;
        mp3_count = 0;
        mp3_first = i;
        fseek(fp, (long)(mp3_start + off), SEEK_SET);
    }
    while (i >= mp3_first + (uint32_t)mp3_count)
        if (!mp3_next()) {
            if (cur == STREAM_SLOT && !stream_done)
                mp3_starved = 1;
            break;
        }
    if (i < mp3_first || i >= mp3_first + (uint32_t)mp3_count) {
        *l = *r = 0;
        return;
    }
    const int16_t *p = mp3_win + (size_t)(i - mp3_first) * 2;
    *l = p[0];
    *r = p[1];
}

/* One source frame as 16-bit left and right, from whichever kind of file this is. */
static void frame_at(uint32_t i, int *l, int *r)
{
    if (is_mp3)
        mp3_frame_at(i, l, r);
    else
        wav_frame_at(i, l, r);
}

/* --- playing ---------------------------------------------------------------------------------- */

/* Frames of the current track that are in the ring but haven't been played. */
static uint64_t queued_src(void)
{
    int q = k86_audio_buffer() - k86_audio_space();
    return q > 0 ? (uint64_t)q * step : 0;
}

/* Where the track really is (what's heard), in source frames. */
static uint32_t heard_frame(void)
{
    uint64_t q = playing ? queued_src() : 0;
    uint64_t p = pos > q ? pos - q : 0;
    uint32_t f = (uint32_t)(p >> 32);
    return f > nframes ? nframes : f;
}

/* Stops the sound. The stream is closed, not just flushed: flushed, the hardware went on playing
 * the last of the ring over and over until the stream was closed. Playing again opens it anew. */
static void stop_sound(void)
{
    playing = draining = 0;
    k86_audio_close();
}

static int load(int i)
{
    stop_sound();
    cur = -1;
    if (fp) {
        fclose(fp);
        fp = 0;
    }
    char path[K86_PATH_MAX + K86_NAME_MAX + 8];
    if (i == STREAM_SLOT)
        snprintf(path, sizeof(path), "%s", STREAM_FILE);
    else
        snprintf(path, sizeof(path), "%s/%s", folder, files[i].name);
    fp = fopen(path, "rb");
    is_mp3 = 0;
    size_t fl = strlen(files[i].name);
    int bad = !fp;
    if (!bad && i == STREAM_SLOT) {             /* a song that's still coming: its length is what Audius said */
        struct stat sb;
        bad = fstat(fileno(fp), &sb) || parse_mp3(fp, (uint32_t)sb.st_size);
        if (!bad) {
            nframes = (uint32_t)((uint64_t)stream_pick.dur * src_rate);
            mp3_bytes = (uint32_t)((uint64_t)stream_pick.dur * (uint32_t)mp3_kbps * 125);
        }
    } else if (!bad) {
        bad = !strcasecmp(files[i].name + fl - 4, ".mp3") ? parse_mp3(fp, files[i].size) : parse_wav(fp, files[i].size);
    }
    if (bad) {
        if (fp) {
            fclose(fp);
            fp = 0;
        }
        snprintf(note, sizeof(note), "Can't play this file");
        return -1;
    }
    note[0] = '\0';
    rb_count = 0;
    if (i == STREAM_SLOT)
        now_tags.artist[0] = now_tags.album[0] = '\0';
    else
        art_read_tags(path, &now_tags);
    cur = i;
    pos = 0;
    step = ((uint64_t)src_rate << 32) / OUT_RATE;
    shown_sec = ~0u;
    return 0;
}

static int mic_state;                           /* the mic test (below) */

/* The home screen's Music widget shows what's playing and sends Previous, Play/Pause and Next: the state is
 * kept in /dev/shm/lkx-music, and a command from the widget is left in /dev/shm/lkx-music-cmd. */
#define STATE_FILE "/dev/shm/lkx-music"
#define STATE_TMP "/dev/shm/lkx-music.tmp"
#define CMD_FILE "/dev/shm/lkx-music-cmd"

static void title_of(int i, char *out, int max);

static void publish(void)
{
    static int last_cur = -2, last_playing = -1;
    if (cur == last_cur && playing == last_playing)
        return;                         /* nothing new */
    last_cur = cur;
    last_playing = playing;
    char title[K86_NAME_MAX] = "";
    if (cur >= 0)
        title_of(cur, title, sizeof(title));
    FILE *f = fopen(STATE_TMP, "w");
    if (!f)
        return;
    fprintf(f, "%s\n%s\n", cur < 0 ? "stopped" : playing ? "playing" : "paused", title);
    fclose(f);
    rename(STATE_TMP, STATE_FILE);
}

static void set_timer(void)
{
    publish();
    /* Idle it still wakes now and then, to take a command from the widget. */
    int ms = playing || mic_state ? 40 : ui_gliding(&page_list) || thumb_next < ntracks ? 16
             : (stream_state == 1 || stream_stalled || art_pid > 0 || (view == 1 && online_busy())) ? 100 : 300;
    k86_timer_set((uint32_t)ms);
}

static void start(int i)
{
    if (i < 0 || (i >= ntracks && i != STREAM_SLOT))
        return;
    if (i != STREAM_SLOT) {             /* a file: no streaming song any more */
        stream_kill();
        stream_state = 0;
    }
    if (load(i)) {
        set_timer();
        return;
    }
    if (k86_audio_open(OUT_RATE)) {
        snprintf(note, sizeof(note), "No sound card");
        return;
    }
    k86_audio_flush();
    playing = 1;
    if (i != STREAM_SLOT)
        selected = i;
    k86_logf("music: playing %s (%u Hz, %d ch, %d bit)", files[i].name, (unsigned)src_rate, src_channels, src_bits);
    set_timer();
}

static void pause_play(void)
{
    if (cur < 0) {
        if (ntracks)
            start(selected >= 0 ? selected : 0);
        return;
    }
    if (playing) {                              /* back to where it's heard, and stop at once */
        uint64_t q = queued_src();
        pos = pos > q ? pos - q : 0;
        stop_sound();
    } else if (!k86_audio_open(OUT_RATE)) {
        if ((uint32_t)(pos >> 32) >= nframes)
            pos = 0;
        playing = 1;
    }
    set_timer();
}

static void stream_begin(const struct online_pick *pk);

static void halt(void)                          /* the end: stopped, at the start */
{
    stop_sound();
    pos = 0;
}

static void go_next(int dir)
{
    if (cur == STREAM_SLOT) {           /* another song in the Online results */
        struct online_pick pk;
        if (shuffle ? online_random(stream_pick.id, &pk) : online_neighbour(stream_pick.id, dir, &pk))
            stream_begin(&pk);
        else
            halt();
        return;
    }
    if (!ntracks)
        return;
    int i = cur < 0 ? 0 : (cur + dir + ntracks) % ntracks;
    if (shuffle && ntracks > 1) {
        if (dir < 0 && nhistory) {
            i = history[--nhistory];
        } else {
            if (nhistory == 32)
                memmove(history, history + 1, sizeof(history[0]) * (size_t)--nhistory);
            if (cur >= 0)
                history[nhistory++] = cur;
            i = rand() % (ntracks - 1);
            if (i >= cur && cur >= 0)
                i++;
            run_count++;
        }
    }
    start(i);
}

/* A song played to its end. */
static void song_ended(void)
{
    if (repeat == 2) {
        stream_final = 0;
        start(cur);
    } else if (cur == STREAM_SLOT) {
        go_next(1);
    } else if (!repeat && (shuffle ? run_count >= ntracks - 1 : cur >= ntracks - 1)) {
        run_count = 0;
        halt();
    } else if (ntracks > 1) {
        go_next(1);
    } else if (repeat) {
        start(cur);
    } else {
        halt();
    }
}

static void seek_to(int x, int x0, int w)
{
    if (cur < 0 || w <= 0)
        return;
    int d = x - x0;
    d = d < 0 ? 0 : d > w ? w : d;
    pos = ((uint64_t)((uint64_t)nframes * (uint64_t)d / (uint64_t)w)) << 32;
    k86_audio_flush();
    draining = 0;
}

/* Makes sound for the ring while there's room. Returns 1 when the track ended. */
static int feed(void)
{
    int16_t buf[CHUNK * 2];
    mp3_starved = 0;
    for (;;) {
        int space = k86_audio_space();
        if (space < 256)
            return 0;
        uint32_t first = (uint32_t)(pos >> 32);
        if (first >= nframes)
            return 1;
        int n = space < CHUNK ? space : CHUNK;
        int made = 0;
        while (made < n) {
            uint32_t i = (uint32_t)(pos >> 32);
            if (i >= nframes)
                break;
            int l0, r0, l1, r1;
            frame_at(i, &l0, &r0);
            frame_at(i + 1 < nframes ? i + 1 : i, &l1, &r1);
            if (mp3_starved)
                break;                          /* the song hasn't come this far: wait for it */
            int frac = (int)((pos >> 16) & 0xffff);
            buf[made * 2] = (int16_t)(l0 + (int)(((int64_t)(l1 - l0) * frac) >> 16));
            buf[made * 2 + 1] = (int16_t)(r0 + (int)(((int64_t)(r1 - r0) * frac) >> 16));
            pos += step;
            made++;
        }
        int w = k86_audio_write(buf, made);
        if (w < 0)
            return 0;
        if (w < made) {                         /* not all taken: those frames come again */
            pos -= (uint64_t)(made - w) * step;
            return 0;
        }
        if (mp3_starved)
            return 0;
    }
}

/* --- mic test: records 4 seconds from the phone's microphone, then plays them back ------------- */

#define MIC_RATE 48000
#define MIC_SECS 4
static int16_t mic_buf[MIC_RATE * MIC_SECS];
static int mic_state;                           /* 0 idle, 1 recording, 2 playing it back */
static int mic_len, mic_pos, mic_peak, mic_gain;
static uint32_t mic_t0;

static void mic_stop_now(void);

static void mic_stop(void)
{
    k86_logf("music: mic test: stop (state %d)", mic_state);
    mic_stop_now();
}

static void mic_stop_now(void)
{
    k86_mic_close();
    k86_audio_close();
    mic_state = 0;
}

static void mic_start(void)
{
    if (playing) {                              /* the song is paused for the test */
        uint64_t q = queued_src();
        pos = pos > q ? pos - q : 0;
    }
    stop_sound();
    int e = k86_mic_open(MIC_RATE);
    if (e) {
        snprintf(note, sizeof(note), "Mic failed (%d)", e);
        return;
    }
    mic_len = mic_pos = mic_peak = 0;
    mic_t0 = k86_uptime_ms();
    mic_state = 1;
    k86_log("music: mic test: recording");
    snprintf(note, sizeof(note), "Recording... speak");
}

static void mic_tick(void)
{
    if (mic_state == 1) {
        int want = MIC_RATE * MIC_SECS - mic_len;
        int n = k86_mic_read(mic_buf + mic_len, want < 4096 ? want : 4096);
        if (n < 0) {
            snprintf(note, sizeof(note), "Mic read failed (%d)", n);
            mic_stop();
            return;
        }
        for (int i = 0; i < n; i++) {
            int v = mic_buf[mic_len + i];
            v = v < 0 ? -v : v;
            if (v > mic_peak)
                mic_peak = v;
        }
        mic_len += n;
        if (!mic_len && k86_uptime_ms() - mic_t0 > 1500) {
            snprintf(note, sizeof(note), "Mic gives no sound data");
            mic_stop();
            return;
        }
        if (mic_len >= MIC_RATE * MIC_SECS) {
            k86_mic_close();
            if (k86_audio_open(MIC_RATE)) {
                snprintf(note, sizeof(note), "No sound card");
                mic_state = 0;
                return;
            }
            k86_audio_flush();
            mic_gain = mic_peak > 0 ? 16000 * 256 / mic_peak : 256;     /* brought up to a good level */
            if (mic_gain > 256 * 64)
                mic_gain = 256 * 64;
            mic_state = 2;
            k86_logf("music: mic test: recorded %d frames, peak %d, gain %d; playing back", mic_len, mic_peak, mic_gain);
            snprintf(note, sizeof(note), "Mic level %d%%: playing back", mic_peak * 100 / 32768);
        }
    } else if (mic_state == 2) {
        int16_t out[512 * 2];
        for (;;) {
            int space = k86_audio_space();
            int left = mic_len - mic_pos;
            if (left <= 0) {
                if (space >= k86_audio_buffer() - 64) {
                    mic_stop();
                    snprintf(note, sizeof(note), "Mic level %d%%", mic_peak * 100 / 32768);
                }
                return;
            }
            int n = space < 512 ? space : 512;
            n = n < left ? n : left;
            if (n < 256 && left >= 256)
                return;
            for (int i = 0; i < n; i++) {
                int v = mic_buf[mic_pos + i] * mic_gain / 256;
                v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
                out[i * 2] = out[i * 2 + 1] = (int16_t)v;
            }
            int w = k86_audio_write(out, n);
            if (w <= 0)
                k86_logf("music: mic test: write gave %d (space %d, at %d of %d)", w, space, mic_pos, mic_len);
            if (w <= 0)
                return;
            mic_pos += w;
        }
    }
}

/* --- drawing ---------------------------------------------------------------------------------- */

static struct gfx_rect card_rect(void)
{
    return (struct gfx_rect){ UI_SIDE, canvas.h - 24 - CARD_H, canvas.w - 2 * UI_SIDE, CARD_H };
}

/* The seek bar: the slider's track in the player's card. */
static struct gfx_rect bar_rect(void)
{
    struct gfx_rect c = card_rect();
    return (struct gfx_rect){ c.x + 36, c.y + 122 - 7, c.w - 72, 14 };
}

/* Previous, play and pause, next: round buttons along the foot of the card. */
static const int btn_d[3] = { 88, 112, 88 };
static int btn_x(int i)
{
    struct gfx_rect c = card_rect();
    return c.x + c.w / 2 + (i - 1) * 176;
}
static int btn_y(void)
{
    struct gfx_rect c = card_rect();
    return c.y + CARD_H - 24 - 56;
}
static int btn_lit = -1;

static int btn_at(int x, int y)
{
    for (int i = 0; i < 3; i++) {
        int dx = x - btn_x(i), dy = y - btn_y(), r = btn_d[i] / 2 + 8;
        if (dx * dx + dy * dy <= r * r)
            return i;
    }
    return -1;
}

#define ONLINE_TOP 112                          /* where the Online tab's own part starts: under the tabs */
#define ID_VIEW 100
#define ID_TRACK 1000
#define ID_MIC 10
#define ID_RESCAN 11
static const char *const view_names[2] = { "Library", "Online" };

static void layout(void)
{
    page_h = canvas.h - PLAYER_H;
    online_layout(ONLINE_TOP, page_h - 8);
}

static void fmt_time(char *out, int max, uint32_t sec)
{
    snprintf(out, (size_t)max, "%u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
}

static void draw_full(void);
static void draw_all(void);

/* The loaded song's name and artist, as the players show them. */
static void now_names(char *title, int tmax, const char **artist)
{
    if (cur == STREAM_SLOT) {
        snprintf(title, (size_t)tmax, "%s", stream_pick.title);
        *artist = stream_pick.artist;
    } else {
        title_of(cur, title, tmax);
        *artist = now_tags.artist;
    }
}

static void draw_art(struct gfx_surface *s, int x, int y, const uint32_t *px, int side)
{
    gfx_blit_alpha(s, x, y, px, side, side, side);
}

static void draw_player(void)
{
    if (full) {
        if (cur >= 0)
            draw_full();
        else
            draw_all();                 /* the next song wouldn't load: back to the list */
        return;
    }
    const struct theme *t = theme_get();
    struct gfx_rect c = card_rect();
    gfx_fill_rect(&canvas, 0, page_h, canvas.w, PLAYER_H, ui_bg());
    gfx_fill_round_rect(&canvas, c.x, c.y, c.w, c.h, UI_RADIUS, ui_card_colour());

    char title[K86_NAME_MAX];
    const char *artist = "";
    int tx = c.x + UI_PAD;
    if (cur >= 0) {
        now_names(title, sizeof(title), &artist);
        draw_art(&canvas, tx, c.y + 20, thumbs[cur], THUMB);
        tx += THUMB + 20;
    } else {
        snprintf(title, sizeof(title), "%s", note[0] ? note : ntracks ? "Pick a track" : "No music yet");
    }
    int room = c.x + c.w - UI_PAD - tx;
    text_draw_fit(&canvas, tx, c.y + 24, title, room, TEXT_BOLD, t->fg);
    const char *sub = cur >= 0 ? (note[0] ? note : artist[0] ? artist : playing ? "Playing" : "Paused") : "";
    if (sub[0])
        text_draw_fit(&canvas, tx, c.y + 24 + text_height(TEXT_BOLD) + 4, sub, room, TEXT_SMALL, t->fg_dim);

    struct gfx_rect br = bar_rect();
    uint32_t total = cur >= 0 ? nframes : 0, at = scrubbing && total ? 0 : heard_frame();
    int percent = 0;
    if (scrubbing && br.w > 0) {
        int d = scrub_x - br.x;
        d = d < 0 ? 0 : d > br.w ? br.w : d;
        percent = d * 100 / br.w;
        at = (uint32_t)((uint64_t)total * (uint64_t)d / (uint64_t)br.w);
    } else if (total) {
        percent = (int)((uint64_t)100 * at / total);
    }
    ui_slider(&canvas, br.x, br.y + br.h / 2, br.w, percent, scrubbing);

    char a[16], b[16];
    uint32_t rate = src_rate ? src_rate : 1;
    shown_sec = at / rate;
    fmt_time(a, sizeof(a), cur >= 0 ? at / rate : 0);
    fmt_time(b, sizeof(b), cur >= 0 ? total / rate : 0);
    text_draw(&canvas, c.x + UI_PAD, br.y + 14 + 24, a, TEXT_SMALL, t->fg_dim);
    text_draw(&canvas, c.x + c.w - UI_PAD - text_width(b, TEXT_SMALL), br.y + 14 + 24, b, TEXT_SMALL, t->fg_dim);

    ui_round_button(&canvas, btn_x(0), btn_y(), btn_d[0], UI_GLYPH_PREV, 0, btn_lit == 0);
    ui_round_button(&canvas, btn_x(1), btn_y(), btn_d[1], playing ? UI_GLYPH_PAUSE : UI_GLYPH_PLAY, 1, btn_lit == 1);
    ui_round_button(&canvas, btn_x(2), btn_y(), btn_d[2], UI_GLYPH_NEXT, 0, btn_lit == 2);
}

/* --- the whole-screen player ------------------------------------------------------------------- */

#define F_DIM 0xb3b3b3
enum { F_NONE = -1, F_CLOSE, F_SHUFFLE, F_PREV, F_PLAY, F_NEXT, F_REPEAT, F_SEEK, F_SWIPE };
static int f_down = F_NONE, f_x0, f_y0;

struct full_at {
    int side, ax, ay, title_y, bar_x, bar_y, bar_w, ctl_y;
};

static struct full_at full_at(void)
{
    struct full_at f;
    f.side = whole.w - 96;
    if (f.side > whole.h - 560)
        f.side = whole.h - 560;
    if (f.side > ART_MAX)
        f.side = ART_MAX;
    f.side = f.side < 64 ? 64 : f.side;
    f.ax = (whole.w - f.side) / 2;
    int spare = whole.h - f.side - 560;                 /* shared out above and below the picture */
    f.ay = UI_BAR_H + 8 + (spare > 0 ? spare / 3 : 0);
    f.title_y = f.ay + f.side + 44 + (spare > 0 ? spare / 3 : 0);
    f.bar_x = 48;
    f.bar_w = whole.w - 96;
    f.bar_y = f.title_y + 140;
    f.ctl_y = whole.h - 132;
    return f;
}

static int ctl_x(int b)
{
    return b == F_SHUFFLE ? 76 : b == F_PREV ? whole.w / 2 - 168 : b == F_PLAY ? whole.w / 2
           : b == F_NEXT ? whole.w / 2 + 168 : whole.w - 76;
}

/* The big picture of what's loaded, and the colour the page takes from it. */
static void big_load(int side)
{
    if (big_for == cur && big_side == side)
        return;
    big_for = cur;
    big_side = side;
    char title[K86_NAME_MAX], path[K86_PATH_MAX + K86_NAME_MAX + 8];
    const char *artist;
    now_names(title, sizeof(title), &artist);
    int bad;
    if (cur == STREAM_SLOT) {
        bad = art_pid > 0 || art_load_file(ART_FILE, big, side);
    } else {
        song_path(cur, path, sizeof(path));
        bad = art_load_song(path, big, side);
    }
    if (bad)
        art_placeholder(title, big, side);
    uint32_t r = 0, g = 0, b = 0, n = 0;
    for (int i = 0; i < side * side; i += 97, n++) {
        r += big[i] >> 16 & 255;
        g += big[i] >> 8 & 255;
        b += big[i] & 255;
    }
    big_tint = n ? (r / n) << 16 | (g / n) << 8 | b / n : 0x404040;
    big_tint = gfx_mix(big_tint, 0x101010, 150);        /* dark enough for white writing */
}

static void draw_shuffle(int x, int y, uint32_t c)
{
    for (int up = -1; up <= 1; up += 2) {
        gfx_thick_line(&whole, x - 22, y - 12 * up, x - 10, y - 12 * up, 4, c);
        gfx_thick_line(&whole, x - 10, y - 12 * up, x + 8, y + 12 * up, 4, c);
        gfx_thick_line(&whole, x + 8, y + 12 * up, x + 22, y + 12 * up, 4, c);
        gfx_thick_line(&whole, x + 14, y + 12 * up - 8, x + 22, y + 12 * up, 4, c);
        gfx_thick_line(&whole, x + 14, y + 12 * up + 8, x + 22, y + 12 * up, 4, c);
    }
}

static void draw_repeat(int x, int y, uint32_t c, int one)
{
    gfx_thick_line(&whole, x - 22, y + 2, x - 22, y - 8, 4, c);
    gfx_thick_line(&whole, x - 22, y - 8, x - 16, y - 13, 4, c);
    gfx_thick_line(&whole, x - 16, y - 13, x + 18, y - 13, 4, c);
    gfx_thick_line(&whole, x + 11, y - 21, x + 19, y - 13, 4, c);
    gfx_thick_line(&whole, x + 11, y - 5, x + 19, y - 13, 4, c);
    gfx_thick_line(&whole, x + 22, y - 2, x + 22, y + 8, 4, c);
    gfx_thick_line(&whole, x + 22, y + 8, x + 16, y + 13, 4, c);
    gfx_thick_line(&whole, x + 16, y + 13, x - 18, y + 13, 4, c);
    gfx_thick_line(&whole, x - 11, y + 5, x - 19, y + 13, 4, c);
    gfx_thick_line(&whole, x - 11, y + 21, x - 19, y + 13, 4, c);
    if (one)
        text_draw(&whole, x - text_width("1", TEXT_SMALL) / 2, y - text_height(TEXT_SMALL) / 2, "1", TEXT_SMALL, c);
}

static void draw_full(void)
{
    if (cur < 0)
        return;
    const struct theme *t = theme_get();
    struct full_at f = full_at();
    big_load(f.side);
    for (int y = 0; y < whole.h; y++)
        gfx_fill_rect(&whole, 0, y, whole.w, 1, gfx_mix(0x121212, big_tint, (uint32_t)(y * 255 / whole.h)));

    int cy = UI_BAR_H / 2;                              /* the chevron that closes it, and the album */
    gfx_thick_line(&whole, 40, cy - 7, 56, cy + 9, 5, 0xffffff);
    gfx_thick_line(&whole, 56, cy + 9, 72, cy - 7, 5, 0xffffff);
    const char *head = now_tags.album[0] ? now_tags.album : cur == STREAM_SLOT ? "Audius" : "Now Playing";
    int room = whole.w - 224, hw = text_width(head, TEXT_BOLD);
    hw = hw > room ? room : hw;
    text_draw_fit(&whole, (whole.w - hw) / 2, cy - text_height(TEXT_BOLD) / 2, head, room, TEXT_BOLD, 0xffffff);

    draw_art(&whole, f.ax, f.ay, big, f.side);

    char title[K86_NAME_MAX];
    const char *artist;
    now_names(title, sizeof(title), &artist);
    text_draw_fit(&whole, f.bar_x, f.title_y, title, f.bar_w, TEXT_HEADING, 0xffffff);
    const char *sub = note[0] ? note : artist[0] ? artist : "Unknown artist";
    text_draw_fit(&whole, f.bar_x, f.title_y + text_height(TEXT_HEADING) + 8, sub, f.bar_w, TEXT_BODY, F_DIM);

    uint32_t total = nframes, at = heard_frame(), rate = src_rate ? src_rate : 1;
    if (scrubbing) {
        int d = scrub_x - f.bar_x;
        d = d < 0 ? 0 : d > f.bar_w ? f.bar_w : d;
        at = (uint32_t)((uint64_t)total * (uint64_t)d / (uint64_t)f.bar_w);
    }
    int done = total ? (int)((uint64_t)f.bar_w * at / total) : 0;
    gfx_fill_round_rect(&whole, f.bar_x, f.bar_y - 4, f.bar_w, 8, 4, gfx_mix(0xffffff, 0x121212, 70));
    gfx_fill_round_rect(&whole, f.bar_x, f.bar_y - 4, done < 8 ? 8 : done, 8, 4, 0xffffff);
    ui_disc(&whole, f.bar_x + done, f.bar_y, scrubbing ? 18 : 13, 0xffffff);

    char a[16], b[16];
    shown_sec = at / rate;
    fmt_time(a, sizeof(a), at / rate);
    fmt_time(b, sizeof(b), total / rate);
    text_draw(&whole, f.bar_x, f.bar_y + 28, a, TEXT_SMALL, F_DIM);
    text_draw(&whole, f.bar_x + f.bar_w - text_width(b, TEXT_SMALL), f.bar_y + 28, b, TEXT_SMALL, F_DIM);

    uint32_t on = gfx_mix(t->accent_bg, 0xffffff, 190);
    draw_shuffle(ctl_x(F_SHUFFLE), f.ctl_y, shuffle ? on : F_DIM);
    draw_repeat(ctl_x(F_REPEAT), f.ctl_y, repeat ? on : F_DIM, repeat == 2);
    if (shuffle)
        ui_disc(&whole, ctl_x(F_SHUFFLE), f.ctl_y + 34, 4, on);
    if (repeat)
        ui_disc(&whole, ctl_x(F_REPEAT), f.ctl_y + 34, 4, on);
    ui_glyph_draw(&whole, ctl_x(F_PREV), f.ctl_y, 112, UI_GLYPH_PREV, f_down == F_PREV ? F_DIM : 0xffffff);
    ui_glyph_draw(&whole, ctl_x(F_NEXT), f.ctl_y, 112, UI_GLYPH_NEXT, f_down == F_NEXT ? F_DIM : 0xffffff);
    ui_disc(&whole, ctl_x(F_PLAY), f.ctl_y, 68, f_down == F_PLAY ? F_DIM : 0xffffff);
    ui_glyph_draw(&whole, ctl_x(F_PLAY), f.ctl_y, 120, playing ? UI_GLYPH_PAUSE : UI_GLYPH_PLAY, 0x121212);
}

static void draw_empty(struct gfx_surface *s, struct gfx_rect r, int arg, int lit)
{
    (void)arg, (void)lit;
    const struct theme *t = theme_get();
    const char *lines[3] = { "No music yet", "Put .wav or .mp3 files in", MUSIC_DIR };
    int y = r.y + (r.h - text_height(TEXT_HEADING) - 2 * text_height(TEXT_SMALL) - 24) / 2;
    text_draw(s, r.x + (r.w - text_width(lines[0], TEXT_HEADING)) / 2, y, lines[0], TEXT_HEADING, t->fg);
    y += text_height(TEXT_HEADING) + 12;
    for (int i = 1; i < 3; i++, y += text_height(TEXT_SMALL) + 6)
        text_draw(s, r.x + (r.w - text_width(lines[i], TEXT_SMALL)) / 2, y, lines[i], TEXT_SMALL, t->fg_dim);
}

static void build_page(void)
{
    ui_clear(&page_list, canvas.w);
    ui_tabs(&page_list, view_names, 2, view, ID_VIEW);
    if (view != 0)
        return;                                 /* the Online tab draws the rest itself */
    if (!ntracks) {
        ui_target(&page_list, ui_block(&page_list, 200), UI_NONE, draw_empty, 0);
    } else {
        for (int i = 0; i < ntracks; i++)
            ui_add(&page_list, (struct ui_row){ .kind = UI_CHOICE, .id = ID_TRACK + i, .label = titles[i],
                                                .sub = artists[i][0] ? artists[i] : sizes[i], .on = i == cur,
                                                .icon_px = thumbs[i], .icon_side = THUMB });
    }
    ui_caption(&page_list, "Tools");
    ui_add(&page_list, (struct ui_row){ .kind = UI_ACTION, .id = ID_MIC,
                                        .label = mic_state ? "Stop the test" : "Test the microphone" });
    ui_add(&page_list, (struct ui_row){ .kind = UI_ACTION, .id = ID_RESCAN, .label = "Look for songs again" });
}

static void draw_list(void)
{
    if (full)
        return;
    struct gfx_surface pg = gfx_sub(&canvas, (struct gfx_rect){ 0, 0, canvas.w, page_h });
    build_page();
    ui_draw(&page_list, &pg);
    if (view == 1) {
        gfx_fill_rect(&canvas, 0, ONLINE_TOP - 8, canvas.w, page_h - ONLINE_TOP + 8, ui_bg());
        online_draw();
    }
}

/* The loading ring: a song on its way (or run dry), or a list of songs being fetched. */
static void loading_show(void)
{
    k86_loading((stream_state == 1 && cur == STREAM_SLOT) || stream_stalled || (view == 1 && online_waiting()));
}

static void draw_all(void)
{
    loading_show();
    if (full && cur >= 0) {
        draw_full();
        k86_present(0, 0, whole.w, whole.h);
        return;
    }
    full = 0;
    draw_list();
    draw_player();
    ui_present_page(0);
}

static void present_player(void)
{
    if (full) {
        k86_present(0, 0, whole.w, whole.h);
        return;
    }
    ui_present(0, page_h, canvas.w, PLAYER_H);
}

static void present_list(void)
{
    if (full)
        return;
    ui_present(0, 0, canvas.w, page_h);
}

/* --- events ----------------------------------------------------------------------------------- */

static void layout(void);
static void draw_all(void);
static void go_next(int dir);
static void pause_play(void);

/* A command the home screen's widget left: 1 if there was one. */
static int poll_commands(void)
{
    FILE *f = fopen(CMD_FILE, "r");
    if (!f)
        return 0;
    char cmd[16] = "";
    if (!fgets(cmd, sizeof(cmd), f))
        cmd[0] = '\0';
    fclose(f);
    unlink(CMD_FILE);
    if (!strncmp(cmd, "toggle", 6))
        pause_play();
    else if (!strncmp(cmd, "next", 4))
        go_next(1);
    else if (!strncmp(cmd, "prev", 4))
        go_next(-1);
    else
        return 0;
    layout();
    draw_all();
    publish();
    set_timer();
    return 1;
}

static void open_full(int on)
{
    full = on;
    f_down = F_NONE;
    scrubbing = 0;
    k86_keyboard_wanted(0);
    draw_all();
}

/* A finger on the whole-screen player (window coordinates). */
static void full_pointer(const struct wg_pointer *p)
{
    struct full_at f = full_at();
    if (p->down) {
        f_x0 = p->x;
        f_y0 = p->y;
        f_down = F_NONE;
        if (p->y < UI_BAR_H && p->x < 128)
            f_down = F_CLOSE;
        else if (p->y >= f.bar_y - 40 && p->y < f.bar_y + 40)
            f_down = F_SEEK;
        else if (p->y >= f.ay && p->y < f.ay + f.side)
            f_down = F_SWIPE;
        else
            for (int b = F_SHUFFLE; b <= F_REPEAT; b++) {
                int dx = p->x - ctl_x(b), dy = p->y - f.ctl_y;
                if (dx * dx + dy * dy <= 76 * 76)
                    f_down = b;
            }
        scrubbing = f_down == F_SEEK;
    }
    if (f_down == F_SEEK)
        scrub_x = p->x;
    if (p->up) {
        int b = f_down, dx = p->x - f_x0, dy = p->y - f_y0;
        f_down = F_NONE;
        if (b == F_SEEK) {
            scrubbing = 0;
            seek_to(p->x, f.bar_x, f.bar_w);
        } else if (b == F_SWIPE) {
            if (dy > 160 && dy > (dx < 0 ? -dx : dx))
                full = 0;
            else if (dx < -140 || dx > 140)
                go_next(dx < 0 ? 1 : -1);
        } else if (b != F_NONE && dx > -48 && dx < 48 && dy > -48 && dy < 48) {
            if (b == F_CLOSE)
                full = 0;
            else if (b == F_SHUFFLE)
                shuffle = !shuffle, nhistory = 0, run_count = 0;
            else if (b == F_REPEAT)
                repeat = (repeat + 1) % 3;
            else if (b == F_PLAY)
                pause_play();
            else
                go_next(b == F_PREV ? -1 : 1);
        }
        layout();
        draw_all();
    } else if (p->down || f_down == F_SEEK) {
        draw_all();
    }
}

/* One song's real picture and artist, for its row. */
static void thumb_tick(void)
{
    if (thumb_next >= ntracks)
        return;
    int i = thumb_next++;
    char path[K86_PATH_MAX + K86_NAME_MAX + 8];
    song_path(i, path, sizeof(path));
    struct art_tags tg;
    art_read_tags(path, &tg);
    snprintf(artists[i], sizeof(artists[i]), "%s", tg.artist);
    int got = !art_load_song(path, thumbs[i], THUMB);
    if (!got)
        art_placeholder(titles[i], thumbs[i], THUMB);
    if (view == 0 && !full && (got || tg.artist[0] || thumb_next == ntracks)) {
        draw_list();
        present_list();
    }
}

static void art_kill(void)
{
    if (art_pid > 0) {
        kill(art_pid, SIGKILL);
        waitpid(art_pid, 0, 0);
        art_pid = 0;
    }
}

/* --- the Online tab's song: downloaded into a file as it plays ---------------------------------------- */

static void stream_kill(void)
{
    if (dl_pid > 0) {
        kill(dl_pid, SIGKILL);
        waitpid(dl_pid, 0, 0);
        dl_pid = 0;
    }
}

static void stream_begin(const struct online_pick *pk)
{
    stop_sound();
    if (fp) {
        fclose(fp);
        fp = 0;
    }
    stream_kill();
    unlink(STREAM_FILE);
    stream_pick = *pk;
    now_tags.artist[0] = now_tags.album[0] = '\0';
    art_kill();
    unlink(ART_FILE);
    art_placeholder(pk->title, thumbs[STREAM_SLOT], THUMB);
    big_for = -1;
    art_pid = pk->art[0] ? online_art(pk->art, ART_FILE) : 0;
    snprintf(files[STREAM_SLOT].name, sizeof(files[STREAM_SLOT].name), "%.34s - %.20s.mp3", pk->title, pk->artist);
    files[STREAM_SLOT].size = 0;
    dl_pid = online_download(pk->id, STREAM_FILE);
    stream_done = stream_stalled = stream_final = 0;
    playing = draining = 0;
    pos = 0;
    nframes = 0;
    src_rate = 0;
    cur = dl_pid > 0 ? STREAM_SLOT : -1;
    stream_state = dl_pid > 0 ? 1 : 0;
    snprintf(note, sizeof(note), "%s", dl_pid > 0 ? "" : "Can't start the download");
    shown_sec = ~0u;
    set_timer();
}

/* Called often: the download ending, the first part arriving, a stall ending. 1 if the screen changed. */
static int stream_tick(void)
{
    int changed = 0;
    if (art_pid > 0) {
        int st = 0;
        if (waitpid(art_pid, &st, WNOHANG) == art_pid) {
            art_pid = 0;
            if (WIFEXITED(st) && WEXITSTATUS(st) == 0 && !art_load_file(ART_FILE, thumbs[STREAM_SLOT], THUMB)) {
                big_for = -1;
                changed = 1;
            }
        }
    }
    if (dl_pid > 0) {
        int st = 0;
        if (waitpid(dl_pid, &st, WNOHANG) == dl_pid) {
            dl_pid = 0;
            stream_done = 1;
            if (!(WIFEXITED(st) && WEXITSTATUS(st) == 0) && stream_state == 1) {
                snprintf(note, sizeof(note), "Can't load this song");
                stream_state = 0;
                cur = -1;
                changed = 1;
            }
        }
    }
    struct stat sb;
    int have = !stat(STREAM_FILE, &sb);
    if (stream_state == 1 && cur == STREAM_SLOT && have && sb.st_size >= 49152) {
        stream_state = 2;
        start(STREAM_SLOT);
        changed = 1;
    }
    if (stream_state == 2 && stream_done && !stream_final && cur == STREAM_SLOT && have && is_mp3 && mp3_kbps > 0) {
        stream_final = 1;               /* all of it is here: the real length, from its size */
        mp3_bytes = (uint32_t)sb.st_size > mp3_start ? (uint32_t)sb.st_size - mp3_start : 1;
        nframes = (uint32_t)((uint64_t)mp3_bytes * 8 * src_rate / ((uint64_t)mp3_kbps * 1000));
    }
    if (stream_state == 2 && stream_stalled && have && (stream_done || sb.st_size > stall_size + 32768)) {
        if (!k86_audio_open(OUT_RATE)) {        /* enough has come: on again */
            k86_audio_flush();
            stream_stalled = 0;
            playing = 1;
            note[0] = '\0';
            changed = 1;
        }
    }
    return changed;
}

static void on_timer(void)
{
    if (poll_commands())
        return;
    if (stream_tick() || (view == 1 && online_tick())) {
        layout();
        draw_all();
    }
    if (mic_state) {
        static char last_note[64];
        int was = mic_state;
        mic_tick();
        if (was != mic_state || strcmp(last_note, note)) {
            snprintf(last_note, sizeof(last_note), "%s", note);
            layout();
            draw_all();
        }
    }
    if (ui_gliding(&page_list)) {
        ui_tick(&page_list, k86_uptime_ms());
        draw_list();
        present_list();
    }
    thumb_tick();
    if (playing) {
        if (!draining && feed()) {
            draining = 1;                       /* all of it is in the ring: wait for it to play */
        }
        if (mp3_starved && !stream_stalled && k86_audio_buffer() - k86_audio_space() < 2048) {
            struct stat sb;                     /* the song hasn't come as far as this and the sound ran out: stop, and wait */
            stall_size = !stat(STREAM_FILE, &sb) ? (long)sb.st_size : 0;
            k86_audio_close();
            playing = 0;
            stream_stalled = 1;
            note[0] = '\0';
            layout();
            loading_show();
            draw_player();
            present_player();
            set_timer();
            return;
        }
        if (draining && k86_audio_space() >= k86_audio_buffer() - 64) {
            draining = 0;
            song_ended();
            layout();
            draw_list();
            draw_player();
            present_list();
            present_player();
            set_timer();
            return;
        }
        uint32_t rate = src_rate ? src_rate : 1;
        if (!scrubbing && heard_frame() / rate != shown_sec) {      /* the second changed */
            draw_player();
            present_player();
        }
    }
    set_timer();
}

enum owner { O_NONE, O_PAGE, O_ONLINE, O_SEEK, O_BUTTON, O_CARD };
static enum owner owner;
static int btn_down = -1;

static void set_view(int v)
{
    if (view == v)
        return;
    view = v;
    if (!v)
        k86_keyboard_wanted(0);
    ui_reset(&page_list);
    layout();
    draw_all();
}

/* Something on the page was tapped. */
static void tapped(int id)
{
    if (id >= ID_VIEW && id < ID_VIEW + 2) {
        set_view(id - ID_VIEW);
    } else if (id >= ID_TRACK && id < ID_TRACK + ntracks) {
        start(id - ID_TRACK);
        draw_list();
        draw_player();
        ui_present_page(0);
    } else if (id == ID_MIC) {
        if (mic_state)
            mic_stop();
        else
            mic_start();
        draw_all();
    } else if (id == ID_RESCAN) {
        scan();
        layout();
        draw_all();
    }
}

static void press_button(int i)
{
    if (i == 1) {
        pause_play();
    } else {
        go_next(i == 0 ? -1 : 1);
    }
    layout();
    draw_list();
    present_list();
    draw_player();
    present_player();
}

static void on_pointer(struct k86_event *ev)
{
    if (full) {
        struct wg_pointer fp_ = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
        full_pointer(&fp_);
        set_timer();
        return;
    }
    enum ui_tapped bar;
    if (ui_bar_pointer(ev, &bar))
        return;
    ev->y -= UI_BAR_H;                          /* from here, the body's own coordinates */
    struct wg_pointer p = wg_pointer_make(ev->x, ev->y, ev->buttons, ev->changed, ev->time_ms);
    struct gfx_rect br = bar_rect();

    if (p.down) {                               /* who gets this finger */
        int b = btn_at(p.x, p.y);
        owner = O_NONE;
        if (cur >= 0 && p.x >= br.x - 28 && p.x < br.x + br.w + 28 && p.y >= br.y - 36 && p.y < br.y + br.h + 36) {
            owner = O_SEEK;
            scrubbing = 1;
            scrub_x = p.x;
            draw_player();
            present_player();
        } else if (b >= 0) {
            owner = O_BUTTON;
            btn_down = btn_lit = b;
            draw_player();
            present_player();
        } else if (p.y < page_h) {
            owner = view == 1 && p.y >= ONLINE_TOP ? O_ONLINE : O_PAGE;
        } else if (cur >= 0 && p.y >= card_rect().y) {
            owner = O_CARD;
        }
    }
    if (owner == O_SEEK) {
        scrub_x = p.x;
        if (p.up) {
            scrubbing = 0;
            seek_to(p.x, br.x, br.w);
            owner = O_NONE;
        }
        draw_player();
        present_player();
    } else if (owner == O_CARD) {
        if (p.up) {
            owner = O_NONE;
            if (p.y >= card_rect().y && cur >= 0)
                open_full(1);
        }
    } else if (owner == O_BUTTON) {
        int over = btn_at(p.x, p.y) == btn_down;
        int lit = p.held && over ? btn_down : -1;
        if (lit != btn_lit) {
            btn_lit = lit;
            draw_player();
            present_player();
        }
        if (p.up) {
            int fire = over ? btn_down : -1;
            btn_lit = btn_down = -1;
            owner = O_NONE;
            if (fire >= 0)
                press_button(fire);
            else {
                draw_player();
                present_player();
            }
        }
    } else if (owner == O_ONLINE) {
        int redraw = online_pointer(&p);
        struct online_pick pk;
        if (online_take_pick(&pk)) {
            stream_begin(&pk);
            draw_all();
        } else if (redraw) {
            draw_list();
            present_list();
        }
        if (p.up)
            owner = O_NONE;
    } else if (owner == O_PAGE) {
        int id = ui_pointer(&page_list, ev);
        if (p.up)
            owner = O_NONE;
        if (id != UI_NONE) {
            tapped(id);
        } else if (page_list.dirty || ui_gliding(&page_list)) {
            draw_list();
            present_list();
        }
    }
    set_timer();
}

int main(int argc, char **argv)
{
    int helper = online_helper_main(argc, argv);
    if (helper >= 0)
        return helper;                  /* `music --api ...` / `music --dl ...`: no window */
    if (k86_window_open(&win))
        return 1;
    const char *dir = getenv("LKX_MUSIC_DIR");      /* a test folder on the PC, which has no /extras */
    if (dir && *dir)
        folder = dir;
    whole = (struct gfx_surface){ win.canvas, win.w, win.h, win.stride };
    k86_window_bare(1);                         /* no header bar of the shell's: ui.c draws ours */
    ui_bind(&whole);
    canvas = ui_body();
    ui_bar_set("Music", 0);
    ui_reset(&page_list);
    online_init(&canvas);
    srand(k86_uptime_ms());
    layout();
    scan();
    layout();
    draw_all();
    k86_log("music: open");
    set_timer();                        /* publishes the state, and wakes now and then for the widget */
    for (;;) {
        struct k86_event ev;
        k86_keyboard_wanted(!full && view == 1 && online_wants_keyboard());
        k86_back_wanted(full);
        if (k86_wait_event(&ev))
            return 1;
        switch (ev.type) {
        case K86_EVENT_POINTER:
            on_pointer(&ev);
            break;
        case K86_EVENT_KEY:
            if (full) {
                if (ev.key.key == KEY_ESC)
                    open_full(0);
            } else if (view == 1 && online_key(&ev.key)) {
                draw_list();
                present_list();
            }
            break;
        case K86_EVENT_TIMER:
            on_timer();
            break;
        case K86_EVENT_SCROLL:
            if (full)
                break;
            ev.y -= UI_BAR_H;
            if (view == 1) {
                if (online_scroll(ev.x, ev.y, ev.id)) {
                    draw_list();
                    present_list();
                }
            } else {
                ui_wheel(&page_list, ev.id);
                if (page_list.dirty) {
                    draw_list();
                    present_list();
                }
            }
            break;
        case K86_EVENT_THEME:
            layout();
            draw_all();
            break;
        case K86_EVENT_RESIZE:
            whole.w = ev.x;
            whole.h = ev.y;
            ui_bind(&whole);
            canvas = ui_body();
            layout();
            draw_all();
            break;
        case K86_EVENT_CLOSE:
            stop_sound();
            mic_stop();
            stream_kill();
            art_kill();
            unlink(ART_FILE);
            unlink(STREAM_FILE);
            unlink(STATE_FILE);
            return 0;
        default:
            break;
        }
    }
}
