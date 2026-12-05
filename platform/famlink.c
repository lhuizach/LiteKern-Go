/* LiteKern Go: the family controls' link to the parents' phones (see kernel/famlink.h).
 *
 * Test hooks (PC):
 *   LKX_FAMILY_CONF=PATH  the server's address and public key ("url=..." and "key=..." lines), in
 *                         place of the system's /usr/lib/litekern/family.conf.
 *   LKX_FAMNET=PATH       the program that makes the calls, in place of lkx-famnet beside the shell. */
#include "kernel/desktop.h"
#include "kernel/errno.h"
#include "kernel/family.h"
#include "kernel/famlink.h"
#include "kernel/famrules.h"
#include "kernel/machine.h"
#include "kernel/printk.h"
#include "kernel/settings.h"
#include "kernel/timing.h"
#include "apps/r3lay/json.c"            /* the small JSON reader, the shell's copy */
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CONF "/usr/lib/litekern/family.conf"
#define FILE_A "link.a"
#define FILE_B "link.b"
#define FILE_MAX 2048
#define BODY_MAX (16 * 1024)
#define REPLY_MAX (48 * 1024)
#define PARENTS 4
#define EMAIL_LEN 48
#define DONE_MAX 50
#define ANSWERS 16

/* Seconds between check-ins, on the counting clock (family_host_ms). */
#define EVERY_CODE 5                    /* a linking code is showing */
#define EVERY_ASKED 10                  /* waiting for an answer, the screen on */
#define EVERY_ON 60
#define EVERY_OFF 300
#define ASK_WAIT_S (2 * 3600)           /* a request is waited for this long */

enum job { J_NONE, J_REGISTER, J_CODE, J_SYNC, J_UNLINK, J_ASK };

static char url[256], key[256];
static int configured = -1;

static struct {                         /* what's kept on the disk */
    char device[40], secret[72];
    long long last_command;             /* the newest one carried out */
    long long answered[ANSWERS];        /* requests whose answers have been taken */
    int next_answered;
    int ndone;                          /* carried out, not yet told to the server */
    long long done_id[DONE_MAX];
    int done_result[DONE_MAX];
    int nseen;                          /* answers taken, not yet told */
    long long seen[ANSWERS];
    int nparents;
    char parent[PARENTS][EMAIL_LEN];
} k;
static int loaded;
static uint32_t seq;

static enum job job;
static pid_t child;
static int pipe_out = -1;
static char out[REPLY_MAX];
static size_t out_len;
static int sent_done, sent_seen;        /* how much of those lists went with the call in flight */

static int want_code, want_unlink, link_error;
static int look;                        /* one check-in owed: a parent may have linked unseen */
static char code[12];
static uint32_t code_from, code_ms;
static uint32_t synced_ms, next_ms;
static int ever_synced, fails, was_screen = 1, retried;
static struct { int state, reason; char app[32]; uint32_t at; } asked;

/* --- the configuration and the file ----------------------------------------------------------- */

static void configure(void)
{
    const char *path = getenv("LKX_FAMILY_CONF");
    FILE *f = fopen(path ? path : CONF, "r");
    configured = 0;
    if (!f)
        return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!strncmp(line, "url=", 4))
            snprintf(url, sizeof(url), "%s", line + 4);
        else if (!strncmp(line, "key=", 4))
            snprintf(key, sizeof(key), "%s", line + 4);
    }
    fclose(f);
    configured = url[0] && key[0];
}

static void parse(char *t, uint32_t *sq)
{
    memset(&k, 0, sizeof(k));
    for (char *p = strtok(t, "\n"); p; p = strtok(0, "\n")) {
        long long a;
        int b;
        if (sscanf(p, "seq %lld", &a) == 1)
            *sq = (uint32_t)a;
        else if (!strncmp(p, "device ", 7))
            snprintf(k.device, sizeof(k.device), "%s", p + 7);
        else if (!strncmp(p, "secret ", 7))
            snprintf(k.secret, sizeof(k.secret), "%s", p + 7);
        else if (sscanf(p, "last %lld", &a) == 1)
            k.last_command = a;
        else if (sscanf(p, "answered %lld", &a) == 1)
            k.answered[k.next_answered++ % ANSWERS] = a;
        else if (sscanf(p, "done %lld %d", &a, &b) == 2 && k.ndone < DONE_MAX)
            k.done_id[k.ndone] = a, k.done_result[k.ndone++] = b;
        else if (sscanf(p, "seen %lld", &a) == 1 && k.nseen < ANSWERS)
            k.seen[k.nseen++] = a;
        else if (!strncmp(p, "parent ", 7) && k.nparents < PARENTS)
            snprintf(k.parent[k.nparents++], EMAIL_LEN, "%s", p + 7);
    }
}

static void load(void)
{
    static const char *const names[2] = { FILE_A, FILE_B };
    static char text[2][FILE_MAX];
    int best = -1;
    uint32_t best_seq = 0;
    for (int i = 0; i < 2; i++) {
        int n = settings_family_read(names[i], text[i], FILE_MAX - 1);
        if (n == -ENODEV)
            return;                             /* no data disk (yet): ask again */
        if (n <= 0)
            continue;
        text[i][n] = '\0';
        uint32_t sq = 0;
        if (strncmp(text[i], "family-link 1\n", 14) || !strstr(text[i], "\nend\n"))
            continue;                           /* cut off */
        sscanf(text[i] + 14, "seq %u", &sq);
        if (best < 0 || sq > best_seq)
            best = i, best_seq = sq;
    }
    memset(&k, 0, sizeof(k));
    if (best >= 0)
        parse(text[best], &seq);
    loaded = 1;
    kprintf("family: link: %s\n", !k.device[0] ? "not registered" : k.nparents ? "linked" : "no parent linked");
}

static int add(char *text, int room, int n, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static int add(char *text, int room, int n, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(text + n, (size_t)(room - n), fmt, ap);
    va_end(ap);
    return w < 0 || w >= room - n ? room - 1 : n + w;
}

static void save(void)
{
    static char t[FILE_MAX];
    int n = 0;
    n = add(t, FILE_MAX, n, "family-link 1\nseq %u\n", (unsigned)(seq + 1));
    if (k.device[0])
        n = add(t, FILE_MAX, n, "device %s\n", k.device);
    if (k.secret[0])
        n = add(t, FILE_MAX, n, "secret %s\n", k.secret);
    n = add(t, FILE_MAX, n, "last %lld\n", k.last_command);
    for (int i = 0; i < ANSWERS; i++)
        if (k.answered[(k.next_answered + i) % ANSWERS])
            n = add(t, FILE_MAX, n, "answered %lld\n", k.answered[(k.next_answered + i) % ANSWERS]);
    for (int i = 0; i < k.ndone; i++)
        n = add(t, FILE_MAX, n, "done %lld %d\n", k.done_id[i], k.done_result[i]);
    for (int i = 0; i < k.nseen; i++)
        n = add(t, FILE_MAX, n, "seen %lld\n", k.seen[i]);
    for (int i = 0; i < k.nparents; i++)
        n = add(t, FILE_MAX, n, "parent %s\n", k.parent[i]);
    n = add(t, FILE_MAX, n, "end\n");
    if (settings_family_write((seq + 1) % 2 ? FILE_A : FILE_B, t, (uint32_t)n))
        kprintf("family: link: saving failed\n");
    else
        seq++;
}

/* --- calling ---------------------------------------------------------------------------------- */

static int start(enum job j, const char *rpc, const char *body)
{
    char program[256];
    const char *e = getenv("LKX_FAMNET");
    if (e) {
        snprintf(program, sizeof(program), "%s", e);
    } else {
        ssize_t n = readlink("/proc/self/exe", program, sizeof(program) - 16);
        if (n <= 0)
            return -1;
        program[n] = '\0';
        char *slash = strrchr(program, '/');
        if (!slash)
            return -1;
        strcpy(slash + 1, "lkx-famnet");
    }
    int to[2], from[2];
    if (pipe(to))
        return -1;
    if (pipe(from)) {
        close(to[0]), close(to[1]);
        return -1;
    }
    child = fork();
    if (child == 0) {
        dup2(to[0], 0);
        dup2(from[1], 1);
        for (int fd = 3; fd < 1024; fd++)       /* none of the shell's: the screen, the disk, apps */
            close(fd);
        execl(program, "lkx-famnet", (char *)0);
        _exit(127);
    }
    close(to[0]);
    close(from[1]);
    if (child < 0) {
        close(to[1]), close(from[0]);
        return -1;
    }
    static char in[BODY_MAX + 600];
    int n = snprintf(in, sizeof(in), "%s/rest/v1/rpc/%s\n%s\n%s", url, rpc, key, body);
    for (int done = 0; done < n;) {             /* it reads all of it before it does anything */
        ssize_t w = write(to[1], in + done, (size_t)(n - done));
        if (w <= 0)
            break;
        done += (int)w;
    }
    close(to[1]);
    pipe_out = from[0];
    fcntl(pipe_out, F_SETFL, O_NONBLOCK);
    out_len = 0;
    job = j;
    return 0;
}

static int who(char *body, int room)
{
    return add(body, room, 0, "{\"p_device\":\"%s\",\"p_secret\":\"%s\"", k.device, k.secret);
}

static void new_secret(void)
{
    uint8_t r[32] = { 0 };
    int fd = open("/dev/urandom", O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, r, sizeof(r)) : -1;
    if (fd >= 0)
        close(fd);
    if (n != (ssize_t)sizeof(r))
        return;                                 /* no secret is better than a weak one */
    for (int i = 0; i < 32; i++)
        snprintf(k.secret + 2 * i, 3, "%02x", r[i]);
}

/* The state the parents see, as JSON. */
static int state(char *b, int room, int n)
{
    static struct k86_family_ctl c;
    static struct k86_family f;
    famrules_snapshot(&c);
    family_report(&f);
    n = add(b, room, n, "{\"v\":1,\"has_pin\":%d,\"on\":%d,\"locked\":%d,\"left_s\":%d,\"date_known\":%d,"
            "\"weekday\":%d,\"minute\":%d,\"games_limit\":%d,\"games_used_s\":%d,\"lock_now\":%d,\"bonus_s\":%d,"
            "\"today_s\":%u,\"days\":[",
            c.has_pin, c.on, c.locked, c.left_s, c.date_known, c.weekday, c.minute, c.games_limit, c.games_used_s,
            c.lock_now, c.bonus_s, (unsigned)f.today_s);
    for (int i = 0; i < K86_FAMILY_DAYS; i++)
        n = add(b, room, n, "%s{\"wd\":%d,\"s\":%u}", i ? "," : "", f.weekday[i], (unsigned)f.day_s[i]);
    n = add(b, room, n, "],\"week\":[");
    for (int i = 0; i < 7; i++)
        n = add(b, room, n, "%s{\"limit\":%d,\"bed\":%d,\"from\":%d,\"until\":%d}", i ? "," : "", c.day_limit[i],
                c.bed_on[i], c.bed_start[i], c.bed_end[i]);
    n = add(b, room, n, "],\"apps\":[");
    for (int i = 0; i < c.napps; i++) {
        char name[80];
        if (json_quote(c.rules[i].name, name, sizeof(name)) < 0)
            continue;
        n = add(b, room, n, "%s{\"name\":%s,\"mode\":%d,\"limit\":%d,\"game\":%d,\"used_s\":%d,\"reason\":%d}",
                i ? "," : "", name, c.rules[i].mode, c.rules[i].limit_min, c.rules[i].game, c.rules[i].used_s,
                c.rules[i].reason);
    }
    /* Clock and Family take no rules, so they aren't in that list. Their time was used all the same:
     * without them the parents see a total that their apps don't make up. */
    int sent = c.napps;
    for (int i = 0; i < f.napps; i++) {
        int listed = 0;
        for (int j = 0; j < c.napps && !listed; j++)
            listed = !strncmp(c.rules[j].name, f.app[i].name, sizeof(f.app[i].name));
        char name[80];
        if (listed || json_quote(f.app[i].name, name, sizeof(name)) < 0)
            continue;
        n = add(b, room, n, "%s{\"name\":%s,\"mode\":2,\"limit\":-1,\"game\":0,\"used_s\":%u,\"reason\":0,\"fixed\":1}",
                sent++ ? "," : "", name, (unsigned)f.app[i].seconds);
    }
    return add(b, room, n, "]}");
}

static void sync_now(void)
{
    static char b[BODY_MAX];
    int n = who(b, BODY_MAX);
    n = add(b, BODY_MAX, n, ",\"p_state\":");
    n = state(b, BODY_MAX, n);
    n = add(b, BODY_MAX, n, ",\"p_done\":[");
    for (int i = 0; i < k.ndone; i++)
        n = add(b, BODY_MAX, n, "%s{\"id\":%lld,\"result\":%d}", i ? "," : "", k.done_id[i], k.done_result[i]);
    n = add(b, BODY_MAX, n, "],\"p_seen\":[");
    for (int i = 0; i < k.nseen; i++)
        n = add(b, BODY_MAX, n, "%s%lld", i ? "," : "", k.seen[i]);
    add(b, BODY_MAX, n, "]}");
    sent_done = k.ndone;
    sent_seen = k.nseen;
    if (start(J_SYNC, "fam_phone_sync", b))
        next_ms = family_host_ms() + EVERY_ON * 1000;
}

/* --- what comes back -------------------------------------------------------------------------- */

static long long num(const struct json *o, const char *name)
{
    const struct json *v = json_get(o, name);
    return v && v->type == JSON_NUMBER ? atoll(v->text) : 0;
}

static void forget_device(void)
{
    memset(&k, 0, sizeof(k));
    code[0] = '\0';
    asked.state = 0;
    save();
}

static void commands(const struct json *list)
{
    for (const struct json *j = list ? list->first : 0; j; j = j->next) {
        long long id = num(j, "id");
        if (k.ndone >= DONE_MAX)
            continue;
        if (id <= k.last_command) {             /* carried out already: only the telling was lost */
            k.done_id[k.ndone] = id;
            k.done_result[k.ndone++] = 0;
            continue;
        }
        static struct k86_family_ctl c;
        memset(&c, 0, sizeof(c));
        c.op = (int)num(j, "op");
        c.a = (int)num(j, "a"), c.b = (int)num(j, "b"), c.c = (int)num(j, "c"), c.d = (int)num(j, "d");
        snprintf(c.app, sizeof(c.app), "%s", json_str(j, "app"));
        int err = famrules_remote(&c);
        kprintf("family: link: command %d from a parent: %d\n", c.op, err);
        if (!err && c.op == K86_FAMCTL_BONUS && c.a > 0) {
            char line[64];
            snprintf(line, sizeof(line), "A parent gave you %d more minutes", c.a);
            desktop_family_warn(line);
        }
        k.last_command = id;
        k.done_id[k.ndone] = id;
        k.done_result[k.ndone++] = err;
    }
}

static void answers(const struct json *list)
{
    for (const struct json *j = list ? list->first : 0; j; j = j->next) {
        long long id = num(j, "id");
        int old = 0;
        for (int i = 0; i < ANSWERS; i++)
            old |= k.answered[i] == id;
        if (!old) {
            int minutes = (int)num(j, "minutes"), reason = (int)num(j, "reason");
            char line[64];
            if (minutes > 0 && !famrules_grant(reason, json_str(j, "app"), minutes))
                snprintf(line, sizeof(line), "A parent gave you %d more minutes", minutes);
            else
                snprintf(line, sizeof(line), "A parent said no more time for now");
            kprintf("family: link: answer: %d minutes\n", minutes);
            desktop_family_warn(line);
            k.answered[k.next_answered++ % ANSWERS] = id;
            asked.state = 0;                    /* may be asked again another time */
        }
        if (k.nseen < ANSWERS)
            k.seen[k.nseen++] = id;
    }
}

static void synced(const struct json *r)
{
    /* what went with this call has arrived */
    k.ndone -= sent_done;
    memmove(k.done_id, k.done_id + sent_done, (size_t)k.ndone * sizeof(k.done_id[0]));
    memmove(k.done_result, k.done_result + sent_done, (size_t)k.ndone * sizeof(k.done_result[0]));
    k.nseen -= sent_seen;
    memmove(k.seen, k.seen + sent_seen, (size_t)k.nseen * sizeof(k.seen[0]));
    int before = k.nparents;
    const struct json *p = json_get(r, "parents");
    k.nparents = 0;
    for (const struct json *j = p ? p->first : 0; j && k.nparents < PARENTS; j = j->next) {
        char *o = k.parent[k.nparents++];
        const char *s = j->type == JSON_STRING ? j->text : "";
        int n = 0;
        for (; s[n] && n < EMAIL_LEN - 1; n++)
            o[n] = s[n] > ' ' && s[n] < 127 ? s[n] : '?';
        o[n] = '\0';
    }
    if (k.nparents != before) {
        kprintf("family: link: %d parent%s linked\n", k.nparents, k.nparents == 1 ? "" : "s");
        if (k.nparents > before) {
            code[0] = '\0';                     /* it has been used */
            desktop_family_warn("A parent\x88s phone is now linked");
        }
    }
    ever_synced = 1;
    look = 0;
    synced_ms = family_host_ms();
    commands(json_get(r, "commands"));
    answers(json_get(r, "answers"));
    save();
}

static void finished(char *text)
{
    enum job j = job;
    job = J_NONE;
    int status = atoi(text);
    char *body = strchr(text, '\n');
    struct json *r = body && status >= 200 && status < 300 ? json_parse(body + 1) : 0;
    int ok = status >= 200 && status < 300;
    uint32_t now = family_host_ms();
    if (status == 403 && j != J_REGISTER) {     /* the server doesn't know this phone (any more) */
        kprintf("family: link: the server doesn't know this phone: starting again\n");
        forget_device();
        if (j == J_CODE && !retried) {
            retried = 1;
            want_code = 1;
        }
    } else if (j == J_REGISTER && r && r->type == JSON_STRING && strlen(r->text) < sizeof(k.device)) {
        snprintf(k.device, sizeof(k.device), "%s", r->text);
        save();
        want_code = 1;
        kprintf("family: link: registered\n");
    } else if (j == J_CODE && r && json_str(r, "code")[0]) {
        snprintf(code, sizeof(code), "%s", json_str(r, "code"));
        code_from = now;
        code_ms = (uint32_t)num(r, "seconds") * 1000;
        next_ms = now + EVERY_CODE * 1000;
        kprintf("family: link: a code is showing\n");
    } else if (j == J_SYNC && r && r->type == JSON_OBJECT) {
        synced(r);
        int every = code[0] ? EVERY_CODE : asked.state == K86_ASK_SENT && machine_screen_on() ? EVERY_ASKED
                    : machine_screen_on() ? EVERY_ON : EVERY_OFF;
        next_ms = k.ndone || k.nseen ? now : now + (uint32_t)every * 1000;     /* tell them it arrived */
    } else if (j == J_UNLINK && ok) {
        k.nparents = k.ndone = k.nseen = 0;
        code[0] = '\0';
        asked.state = 0;
        save();
        kprintf("family: link: every parent unlinked\n");
    } else if (j == J_ASK && r) {
        asked.state = K86_ASK_SENT;
        asked.at = now;
        next_ms = now + EVERY_ASKED * 1000;
        kprintf("family: link: asked for more time\n");
        desktop_family_warn("Asked your parents for more time");
    } else {
        ok = 0;
    }
    if (ok) {
        link_error = fails = 0;
    } else {
        link_error = 1;
        if (fails < 8)
            fails++;
        int wait = code[0] ? 10 : EVERY_ON << (fails > 3 ? 3 : fails - 1);
        next_ms = now + (uint32_t)(wait > EVERY_OFF ? EVERY_OFF : wait) * 1000;
        if (fails <= 1)
            kprintf("family: link: the server wasn't reached (%d)\n", status);
        if (j == J_ASK) {
            asked.state = K86_ASK_FAILED;
            desktop_family_warn("Couldn\x88t reach your parents. Check Wi-Fi.");
        }
    }
    json_free(r);
    desktop_family_redraw();
}

void famlink_poll(void)
{
    if (configured < 0)
        configure();
    if (!configured || !desktop_started() || !famrules_ready())
        return;
    if (!loaded) {
        load();
        if (!loaded)
            return;
        next_ms = family_host_ms();
        look = k.device[0] && !k.nparents;      /* a code may have been used just before a restart */
    }
    uint32_t now = family_host_ms();
    int screen = machine_screen_on();
    if (screen && !was_screen)
        next_ms = now;                          /* waking: hear from the parents at once */
    was_screen = screen;
    if (code[0] && now - code_from >= code_ms) {
        code[0] = '\0';
        look = 1;                               /* it may have been used in its last seconds */
        next_ms = now;
        desktop_family_redraw();
    }
    if (asked.state == K86_ASK_SENT && now - asked.at >= ASK_WAIT_S * 1000u)
        asked.state = 0;

    if (job != J_NONE) {
        for (;;) {
            ssize_t n = read(pipe_out, out + out_len, sizeof(out) - 1 - out_len);
            if (n > 0) {
                out_len += (size_t)n;
                continue;
            }
            if (n < 0)
                return;                         /* not done yet */
            break;
        }
        close(pipe_out);
        pipe_out = -1;
        waitpid(child, 0, 0);                   /* its output is closed: it has ended */
        out[out_len] = '\0';
        finished(out);
        return;
    }

    char b[256];
    if (want_unlink) {
        want_unlink = 0;
        if (!k.device[0])
            return;
        int n = who(b, sizeof(b));
        add(b, sizeof(b), n, "}");
        start(J_UNLINK, "fam_phone_unlink", b);
    } else if (want_code) {
        want_code = 0;
        if (!k.device[0]) {
            if (!k.secret[0])
                new_secret();
            if (!k.secret[0])
                return;
            add(b, sizeof(b), 0, "{\"p_secret\":\"%s\"}", k.secret);
            start(J_REGISTER, "fam_phone_register", b);
        } else {
            int n = who(b, sizeof(b));
            add(b, sizeof(b), n, "}");
            start(J_CODE, "fam_phone_code", b);
        }
    } else if (asked.state == K86_ASK_SENDING) {
        char name[80];
        if (json_quote(asked.app, name, sizeof(name)) < 0)
            name[0] = '\0';
        int n = who(b, sizeof(b));
        add(b, sizeof(b), n, ",\"p_reason\":%d,\"p_app\":%s}", asked.reason, name[0] ? name : "\"\"");
        if (start(J_ASK, "fam_phone_ask", b))
            asked.state = K86_ASK_FAILED;
    } else if (k.device[0] && (k.nparents || code[0] || look || k.ndone || k.nseen) && (int32_t)(now - next_ms) >= 0) {
        sync_now();
    }
}

/* --- for the shell ---------------------------------------------------------------------------- */

void famlink_fill(struct k86_family_ctl *c, int authed)
{
    if (configured < 0)
        configure();
    c->link = !configured ? K86_LINK_NONE : k.nparents ? K86_LINK_LINKED : K86_LINK_OFF;
    c->nparents = k.nparents;
    c->synced_s = ever_synced ? (int32_t)((family_host_ms() - synced_ms) / 1000) : -1;
    c->link_error = link_error;
    c->link_busy = want_code || want_unlink || job == J_REGISTER || job == J_CODE || job == J_UNLINK;
    if (!authed)
        return;
    if (code[0]) {
        snprintf(c->code, sizeof(c->code), "%s", code);
        c->code_s = (int32_t)((code_ms - (family_host_ms() - code_from)) / 1000);
    }
    for (int i = 0; i < k.nparents && i < K86_FAM_PARENTS; i++)
        snprintf(c->parent[i], sizeof(c->parent[i]), "%s", k.parent[i]);
}

int famlink_code(void)
{
    if (configured <= 0 || !loaded)
        return -ENODEV;
    want_code = 1;
    retried = link_error = 0;
    return 0;
}

int famlink_unlink(void)
{
    if (configured <= 0 || !loaded)
        return -ENODEV;
    want_unlink = 1;
    link_error = 0;
    return 0;
}

int famlink_ask_state(int reason, const char *app)
{
    if (configured <= 0 || !loaded || !k.nparents ||
        (reason != K86_FAM_DAILY && reason != K86_FAM_BEDTIME && reason != K86_FAM_APPTIME && reason != K86_FAM_GAMES))
        return K86_ASK_NO;
    if (asked.state && asked.reason == reason && !strcmp(asked.app, app))
        return asked.state;
    return asked.state == K86_ASK_SENDING ? K86_ASK_SENDING : K86_ASK_CAN;
}

void famlink_ask(int reason, const char *app)
{
    int s = famlink_ask_state(reason, app);
    if (s != K86_ASK_CAN && s != K86_ASK_FAILED)
        return;
    asked.state = K86_ASK_SENDING;
    asked.reason = reason;
    snprintf(asked.app, sizeof(asked.app), "%s", app);
}
