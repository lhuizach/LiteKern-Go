/* LiteKern Go: one call to the family controls' server (kernel/famlink.h), as a program of its own.
 *
 * In:  the address, a line; the public key, a line; the rest is the body (JSON), POSTed.
 * Out: the HTTP status, a line (0: not reached), then the reply.
 *
 * Everything comes in on stdin, so the phone's secret in the body never shows in a process list.
 * libcurl is loaded with dlopen, as apps/r3lay/http.c does (it's in every image; the PC the tests
 * are built on may have no headers for it). Run by root, it becomes "nobody" first. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define OPT_WRITEDATA      10001L
#define OPT_URL            10002L
#define OPT_POSTFIELDS     10015L
#define OPT_USERAGENT      10018L
#define OPT_HTTPHEADER     10023L
#define OPT_CAPATH         10097L
#define OPT_WRITEFUNCTION  20011L
#define OPT_TIMEOUT        13L
#define OPT_CONNECTTIMEOUT 78L
#define OPT_NOSIGNAL       99L
#define INFO_RESPONSE_CODE 0x200002

#define IN_MAX    (64 * 1024)
#define REPLY_MAX (48 * 1024)

static char in[IN_MAX], reply[REPLY_MAX];
static size_t got;

static size_t on_data(char *p, size_t size, size_t count, void *user)
{
    (void)user;
    size_t n = size * count;
    if (got + n >= REPLY_MAX)
        return 0;
    memcpy(reply + got, p, n);
    got += n;
    return n;
}

static int fail(const char *why)
{
    printf("0\n%s\n", why);
    return 1;
}

int main(void)
{
    size_t len = 0;
    for (ssize_t n; len < IN_MAX - 1 && (n = read(0, in + len, IN_MAX - 1 - len)) > 0;)
        len += (size_t)n;
    in[len] = '\0';
    char *key = strchr(in, '\n');
    char *body = key ? strchr(key + 1, '\n') : 0;
    if (!body)
        return fail("bad input");
    *key++ = '\0';
    *body++ = '\0';

    static const char *const names[] = { "libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so" };
    void *lib = 0;
    for (unsigned i = 0; !lib && i < sizeof(names) / sizeof(names[0]); i++)
        lib = dlopen(names[i], RTLD_NOW);
    if (!lib)
        return fail("no libcurl");
    void *(*easy_init)(void);
    int (*easy_setopt)(void *, long, ...);
    int (*easy_perform)(void *);
    int (*easy_getinfo)(void *, int, ...);
    void *(*slist_append)(void *, const char *);
    *(void **)&easy_init = dlsym(lib, "curl_easy_init");
    *(void **)&easy_setopt = dlsym(lib, "curl_easy_setopt");
    *(void **)&easy_perform = dlsym(lib, "curl_easy_perform");
    *(void **)&easy_getinfo = dlsym(lib, "curl_easy_getinfo");
    *(void **)&slist_append = dlsym(lib, "curl_slist_append");
    if (!easy_init || !easy_setopt || !easy_perform || !easy_getinfo || !slist_append)
        return fail("libcurl lacks something");
    if (getuid() == 0 && (setgroups(0, 0) || setgid(65534) || setuid(65534)))
        return fail("couldn't drop root");

    void *c = easy_init();
    if (!c)
        return fail("no curl handle");
    static char header[512];
    snprintf(header, sizeof(header), "apikey: %s", key);
    void *headers = slist_append(0, header);
    headers = slist_append(headers, "Content-Type: application/json");
    easy_setopt(c, OPT_URL, in);
    easy_setopt(c, OPT_HTTPHEADER, headers);
    easy_setopt(c, OPT_POSTFIELDS, body);
    easy_setopt(c, OPT_WRITEFUNCTION, on_data);
    easy_setopt(c, OPT_WRITEDATA, (void *)0);
    easy_setopt(c, OPT_NOSIGNAL, 1L);
    easy_setopt(c, OPT_TIMEOUT, 20L);
    easy_setopt(c, OPT_CONNECTTIMEOUT, 8L);
    easy_setopt(c, OPT_USERAGENT, "LiteKernGo-Family/1.0");
    easy_setopt(c, OPT_CAPATH, "/etc/ssl/certs");
    long status = 0;
    int err = easy_perform(c);
    if (!err)
        easy_getinfo(c, INFO_RESPONSE_CODE, &status);
    printf("%ld\n", status);
    fwrite(reply, 1, got, stdout);
    return 0;
}
