/* Music's album art and tags. A local song's picture is the one inside the MP3 (ID3 "APIC"), or an image
 * file beside it with the same name (or cover.jpg / folder.jpg); a streaming song's is Audius's. With none,
 * a picture is drawn from the song's name. */
#ifndef LKX_MUSIC_ART_H
#define LKX_MUSIC_ART_H

#include <stdint.h>

struct art_tags {
    char artist[64];                    /* in the GUI font's bytes; empty if the file doesn't say */
    char album[64];
};

/* The artist and album in path's ID3 tag. */
void art_read_tags(const char *path, struct art_tags *out);
/* The song's picture, its middle square scaled to side x side (0xAARRGGBB). 0, or -1 if it has none. */
int art_load_song(const char *path, uint32_t *out, int side);
/* The same from an image file. */
int art_load_file(const char *path, uint32_t *out, int side);
/* The drawn picture for a song without one: a colour from its name, and a note. */
void art_placeholder(const char *name, uint32_t *out, int side);

#endif
