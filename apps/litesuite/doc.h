/* LiteSuite's text files: bytes on the disk <-> Unicode characters in memory.
 * The rule (docs/LITESUITE-PLAN.md): a file opened and saved without changes
 * is the same file, byte for byte. So its encoding and line endings are kept. */
#ifndef LITESUITE_DOC_H
#define LITESUITE_DOC_H

#include <stddef.h>
#include <stdint.h>

enum doc_encoding {
    DOC_UTF8,
    DOC_UTF8_BOM,
    DOC_UTF16LE,        /* both with their byte order mark (Notepad's "Unicode") */
    DOC_UTF16BE,
    DOC_CP1252,         /* not valid UTF-8: Windows' old Western encoding */
};

struct doc_format {
    int encoding;
    int crlf;           /* every line ends CR LF: the CRs are taken out and put back */
};

#define DOC_NOT_TEXT  (-1)
#define DOC_NO_MEMORY (-2)

/* A file's n bytes as characters (*text, malloc'd; *count of them). */
int doc_decode(const uint8_t *in, size_t n, uint32_t **text, size_t *count, struct doc_format *f);

/* The file to write (malloc'd; *len bytes), or NULL (no memory). A Windows-1252
 * file that now holds a character it can't is written as UTF-8: f says so. */
uint8_t *doc_encode(const uint32_t *text, size_t count, struct doc_format *f, size_t *len);

/* "Essay.txt" -> "Essay (edited).txt", then "Essay (edited 2).txt" for n = 2; the
 * stem is cut if the whole wouldn't fit in room bytes (NUL included). */
void doc_copy_name(const char *name, const char *tag, int n, char *out, size_t room);

#endif
