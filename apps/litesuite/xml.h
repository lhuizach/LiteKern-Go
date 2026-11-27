/* A small XML reader for the files inside a .docx: it steps through the tags
 * and text without building a tree, never writes to the input, and stops with
 * XML_ERROR at anything broken. Names keep their prefix ("w:p"). */
#ifndef LITESUITE_XML_H
#define LITESUITE_XML_H

#include <stddef.h>
#include <stdint.h>

#define XML_ATTRS 40
#define XML_DEPTH 120

enum xml_kind { XML_EOF, XML_START, XML_END, XML_TEXT, XML_ERROR };

struct xml_slice {
    const char *p;
    int n;
};

struct xml {
    const char *p, *end;
    int depth;                          /* of the element just started; after an end, its parent's */
    struct xml_slice name;              /* XML_START, XML_END */
    struct xml_slice text;              /* XML_TEXT: as written (xml_decode it) */
    int cdata;                          /* ... which is not to be decoded */
    int nattr;
    struct xml_slice attr[XML_ATTRS], value[XML_ATTRS];
    int closing;                        /* <a/>: its end comes next */
    int broken;
};

void xml_init(struct xml *x, const void *data, size_t len);
enum xml_kind xml_next(struct xml *x);

/* The next child element of the one at `depth`: 1 with it started, or 0 when
 * that element has ended. Whatever isn't read of a child is skipped. */
int xml_child(struct xml *x, int depth);

int xml_is(const struct xml *x, const char *name);
/* An attribute of the element just started, decoded into out (cut to fit). 1 if it has it. */
int xml_attr(const struct xml *x, const char *name, char *out, int room);
/* A number, or `otherwise`. */
long xml_attr_num(const struct xml *x, const char *name, long otherwise);

/* The next character of written text, its &...; references decoded; *at moves on.
 * 0 at the end. */
int xml_char(struct xml_slice s, int *at, int raw, uint32_t *cp);

#endif
