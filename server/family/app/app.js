// Go Family: the parents' page for LiteKern Go's family controls (docs/FAMILY-PLAN.md, phase 3).
// It signs a parent in, links the child's phone with the code it shows, shows how things stand
// there and leaves changes for it. The phone decides and enforces; the server is only a mailbox
// (server/family/schema.sql). No libraries, so the same files can go into an Android app.
"use strict";

const CONFIG = window.FAMILY_CONFIG || null;
const SESSION = "go-family-session";
const DAYS = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
const WEEK = [1, 2, 3, 4, 5, 6, 0];                       // Monday first
const OP = { ON: 3, DAY: 4, BED: 5, GAMES: 6, APP: 7, LOCK: 8, BONUS: 9, RESET: 100 };
const WHY = { 1: "locked by a parent", 2: "bedtime", 3: "today's screen time is used up",
              4: "blocked", 5: "its time is used up", 6: "the games' time is used up" };
const LIMITS = [-1, 0, 15, 30, 45, 60, 90, 120, 150, 180, 240, 300, 360, 480];

let session = null;
let phones = null;                  // fam_parent_overview(), null until it has arrived
let fetched = 0;
let view = "home";
let chosen = 0;                     // which phone, if there is more than one
let editDay = -1;                   // the day the rules are shown for, -1: every day
let adding = false;                 // linking another phone
let creating = false;               // making a new sign-in
let dirty = false;                  // something typed that a redraw would lose
let busy = false;
let loadError = "";

// --- little helpers ------------------------------------------------------------------------------

function h(tag, props, ...children) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(props || {})) {
        if (v === undefined || v === null || v === false)
            continue;
        if (k.startsWith("on"))
            e.addEventListener(k.slice(2), v);
        else if (k === "class" || k === "type" || k === "for")
            e.setAttribute(k, v);
        else
            e[k] = v;
    }
    for (const c of children.flat())
        if (c !== null && c !== undefined && c !== false)
            e.append(c);                            // text goes in as text, never as HTML
    return e;
}

const card = (...rows) => h("div", { class: "card" }, ...rows);
const row = (name, ...right) => h("div", { class: "row" }, h("span", { class: "name" }, name), ...right);
const info = (name, value) => row(name, h("span", { class: "value" }, value));
const note = (text, cls) => h("p", { class: cls || "dim" }, text);
const title = (text) => h("h2", null, text);
const button = (text, act, cls) => h("button", { type: "button", class: cls, onclick: act }, text);

// A button that wants a second tap, for what can't be taken back.
function sure(text, again, act, cls) {
    let armed = 0;
    const b = button(text, () => {
        if (!armed) {
            b.textContent = again;
            armed = setTimeout(() => { armed = 0; b.textContent = text; }, 4000);
            return;
        }
        clearTimeout(armed);
        act();
    }, cls);
    return b;
}

let toastTimer = 0;
function toast(text) {
    const t = document.getElementById("toast");
    t.textContent = text;
    t.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { t.hidden = true; }, 4000);
}

function span(seconds) {
    const m = Math.round(seconds / 60);
    if (m < 60)
        return m + " min";
    return Math.floor(m / 60) + " h" + (m % 60 ? " " + (m % 60) + " min" : "");
}

const short = (s) => s < 60 ? "" : s < 3600 ? Math.round(s / 60) + "m" : (s / 3600).toFixed(1) + "h";
const limitWords =(m) => m < 0 ? "No limit" : m === 0 ? "None at all" : span(m * 60);
const clock = (m) => String(Math.floor(m / 60)).padStart(2, "0") + ":" + String(m % 60).padStart(2, "0");
const minutesOf = (t) => { const [a, b] = t.split(":").map(Number); return a * 60 + b; };

function ago(iso) {
    if (!iso)
        return "never";
    const s = Math.max(0, (Date.now() - Date.parse(iso)) / 1000);
    if (s < 90)
        return "just now";
    if (s < 3600)
        return Math.round(s / 60) + " min ago";
    if (s < 48 * 3600)
        return Math.round(s / 3600) + " h ago";
    return Math.round(s / 86400) + " days ago";
}

// --- the server ----------------------------------------------------------------------------------

class Refused extends Error {
    constructor(status, body) {
        super((body && (body.msg || body.message || body.error_description)) || "the server said " + status);
        this.status = status;
        this.code = body && (body.error_code || body.code);
    }
}

async function post(path, body, token) {
    const headers = { "apikey": CONFIG.key, "Content-Type": "application/json" };
    if (token)
        headers.Authorization = "Bearer " + token;
    let res;
    try {
        res = await fetch(CONFIG.url + path, { method: "POST", headers, body: JSON.stringify(body || {}),
                                               signal: AbortSignal.timeout(20000) });
    } catch (e) {
        throw new Error("Couldn't reach the server. Check your connection.");
    }
    const text = await res.text();
    let json = null;
    try { json = text ? JSON.parse(text) : null; } catch (e) { /* not JSON */ }
    if (!res.ok)
        throw new Refused(res.status, json);
    return json;
}

function keep(answer) {
    session = { access: answer.access_token, refresh: answer.refresh_token,
                until: Date.now() + (answer.expires_in || 3600) * 1000,
                email: (answer.user && answer.user.email) || (session && session.email) || "" };
    localStorage.setItem(SESSION, JSON.stringify(session));
}

function drop() {
    session = null;
    phones = null;
    view = "home";
    adding = dirty = false;
    localStorage.removeItem(SESSION);
}

let renewing = null;                // one at a time: a refresh token works once
function renew() {
    if (!renewing)
        renewing = post("/auth/v1/token?grant_type=refresh_token", { refresh_token: session.refresh })
            .then(keep)
            .catch((e) => {
                if (e instanceof Refused && e.status >= 400 && e.status < 500 && e.status !== 429) {
                    drop();
                    draw();
                    toast("Please sign in again.");
                }
                throw e;
            })
            .finally(() => { renewing = null; });
    return renewing;
}

async function call(name, args) {
    if (Date.now() > session.until - 60000)
        await renew();
    try {
        return await post("/rest/v1/rpc/" + name, args, session.access);
    } catch (e) {
        if (!(e instanceof Refused) || e.status !== 401)
            throw e;
        await renew();
        return await post("/rest/v1/rpc/" + name, args, session.access);
    }
}

async function load() {
    if (!session)
        return;
    const before = JSON.stringify(phones);
    try {
        const got = await call("fam_parent_overview", {});
        if (!session)
            return;
        phones = got || [];
        fetched = Date.now();
        loadError = "";
    } catch (e) {
        loadError = e.message;
    }
    if (!dirty && !typing() && (JSON.stringify(phones) !== before || loadError || Date.now() - drawn > 55000))
        draw();
}

const typing = () => ["INPUT", "SELECT"].includes((document.activeElement || {}).tagName);

// Runs one thing the parent asked for, then looks again.
async function act(work, done) {
    if (busy)
        return;
    busy = true;
    try {
        await work();
        dirty = false;
        if (done)
            toast(done);
    } catch (e) {
        toast(e.message);
    }
    busy = false;
    await load();
    draw();
}

const phone = () => phones && phones[Math.min(chosen, phones.length - 1)];

function send(op, args, app) {
    const a = args || [];
    const device = phone().device;
    return () => call("fam_parent_command", { p_device: device, p_op: op, p_a: a[0] || 0, p_b: a[1] || 0,
                                              p_c: a[2] || 0, p_d: a[3] || 0, p_app: app || "" });
}

const command = (op, args, app) => act(send(op, args, app), "Sent. The phone takes it at its next check-in.");

// --- signing in and linking -----------------------------------------------------------------------

function signPage() {
    const email = h("input", { type: "email", autocomplete: "username", required: true });
    const pass = h("input", { type: "password", autocomplete: creating ? "new-password" : "current-password",
                              required: true, minLength: 8 });
    const said = h("p", { class: "bad" });
    const go = h("button", { type: "submit", class: "main" }, creating ? "Create my sign-in" : "Sign in");
    const form = h("form", {
        novalidate: true,
        onsubmit: async (ev) => {
            ev.preventDefault();
            said.textContent = "";
            if (!email.value.includes("@") || pass.value.length < (creating ? 8 : 1)) {
                said.textContent = creating ? "Give an email address and a password of 8 or more."
                                            : "Give your email address and password.";
                return;
            }
            go.disabled = true;
            const body = { email: email.value.trim(), password: pass.value };
            try {
                const got = await post(creating ? "/auth/v1/signup" : "/auth/v1/token?grant_type=password", body);
                if (got && got.access_token) {
                    keep(got);
                    creating = dirty = false;
                    await load();
                    draw();
                    return;
                }
                creating = dirty = false;
                draw();
                toast("Check your email to confirm the address, then sign in.");
            } catch (e) {
                said.textContent =
                    e.code === "email_address_not_authorized" || e.code === "over_email_send_rate_limit"
                        ? "The server couldn't send the confirmation email. Ask whoever set it up."
                    : e.code === "email_not_confirmed" ? "That address isn't confirmed yet. Check your email."
                    : e.code === "invalid_credentials" ? "That email or password isn't right."
                    : e.message;
                go.disabled = false;
            }
        },
        oninput: () => { dirty = true; },
    },
        h("label", { class: "field" }, h("span", null, "Email"), email),
        h("label", { class: "field" }, h("span", null, "Password"), pass),
        h("div", { class: "buttons" }, go), said);
    return [form, button(creating ? "I have a sign-in already" : "New here? Create a sign-in",
                         () => { creating = !creating; dirty = false; draw(); }, "plain")];
}

function linkPage() {
    const code = h("input", { type: "text", class: "code", inputMode: "numeric", autocomplete: "off", maxLength: 9,
                              placeholder: "0000 0000" });
    code.addEventListener("input", () => {
        const d = code.value.replace(/\D/g, "").slice(0, 8);
        code.value = d.length > 4 ? d.slice(0, 4) + " " + d.slice(4) : d;
        dirty = d.length > 0;
    });
    const link = () => {
        const d = code.value.replace(/\D/g, "");
        if (d.length !== 8)
            return toast("The code has 8 digits.");
        act(async () => {
            const got = await call("fam_parent_link", { p_code: d });
            if (!got.ok)
                throw new Error(got.why === "wait" ? "Too many wrong codes. Try again in an hour."
                                : got.why === "full" ? "That phone has as many parents as it can."
                                : "That code isn't right, or it has run out.");
            adding = false;
            chosen = 99;                            // the newest is last
            view = "home";
        }, "Linked.");
    };
    return [
        card(h("div", { class: "pad" },
            h("p", null, "On the child's phone open Family, then Parent controls (your PIN), then Parents' phones, "
                         + "and choose Show a linking code."),
            code,
            h("div", { class: "buttons" }, button("Link the phone", link, "main")))),
        adding ? button("Cancel", () => { adding = dirty = false; draw(); }, "plain")
               : button("Sign out", signOut, "plain"),
    ];
}

function signOut() {
    const token = session.access;
    drop();
    draw();
    post("/auth/v1/logout?scope=local", {}, token).catch(() => {});
}

// --- the pages about a phone ----------------------------------------------------------------------

function commandWords(c) {
    const on = c.a ? "on" : "off";
    const day = (d) => d < 0 ? "every day" : DAYS[d];
    switch (c.op) {
    case OP.ON: return "Controls " + on;
    case OP.DAY: return "Screen time " + day(c.a) + ": " + limitWords(c.b).toLowerCase();
    case OP.BED: return "Bedtime " + day(c.a) + ": " + (c.b ? clock(c.c) + " to " + clock(c.d) : "off");
    case OP.GAMES: return "Games: " + limitWords(c.a).toLowerCase();
    case OP.APP: return c.app + ": " + (c.a === 1 ? "blocked" : c.a === 2 ? "always open"
                                        : c.b < 0 ? "allowed" : limitWords(c.b).toLowerCase() + " a day");
    case OP.LOCK: return c.a ? "Lock now" : "Unlock";
    case OP.BONUS: return c.a ? c.a + " more minutes" : "Take back extra time";
    case OP.RESET: return "Reset the controls";
    default: return "A change";
    }
}

function requestWords(r) {
    return r.reason === 2 ? "more time at bedtime" : r.reason === 3 ? "more screen time"
         : r.reason === 5 ? "more time for " + r.app : r.reason === 6 ? "more time for games" : "more time";
}

const waiting = (p) => p.commands.filter((c) => !c.done_at);
const open = (p) => p.requests.filter((r) => !r.answered_at && Date.now() - Date.parse(r.created_at) < 2 * 3600e3);

function homePage(p) {
    const s = p.state;
    const out = [];
    for (const r of open(p)) {
        const answer = (m) => act(() => call("fam_parent_answer", { p_request: r.id, p_minutes: m })
            .then((first) => { if (!first) throw new Error("It was answered already."); }),
            m ? "Sent " + m + " minutes." : "Said no.");
        out.push(h("div", { class: "card ask" }, h("div", { class: "pad" },
            h("div", null, "Asking for " + requestWords(r)),
            h("div", { class: "dim" }, ago(r.created_at)),
            h("div", { class: "buttons" }, [15, 30, 60].map((m) => button("+" + m, () => answer(m), "main")),
                button("No", () => answer(0))))));
    }
    const stale = !p.seen_at || Date.now() - Date.parse(p.seen_at) > 11 * 60e3;
    if (!s) {
        out.push(note("Waiting for the phone's first check-in. It needs to be on, with Wi-Fi."));
        return out;
    }
    const now = !s.has_pin || !s.on ? "Controls are off" : s.locked ? "Locked: " + WHY[s.locked]
              : s.bonus_s ? "Open, with " + span(s.bonus_s) + " extra" : "Open";
    out.push(card(
        h("div", { class: "pad" },
            h("div", { class: "dim" }, "Screen time today"),
            h("div", { class: "big" }, span(s.today_s)),
            h("div", null, now),
            s.on && !s.locked && s.left_s >= 0 ? h("div", { class: "dim" }, span(s.left_s) + " left") : null),
        h("div", { class: "pad dim" + (stale ? " bad" : "") }, "Last check-in " + ago(p.seen_at)
            + (stale ? ". Changes wait until the phone is on with Wi-Fi." : ""))));
    if (!s.has_pin)
        out.push(note("No parents' PIN is set on the phone, so nothing is limited. Set one there: Family, "
                      + "Parent controls.", "bad"));
    if (s.has_pin && !s.on)
        out.push(h("div", { class: "buttons" }, button("Switch the controls on", () => command(OP.ON, [1]), "main")));
    if (s.on) {
        out.push(h("div", { class: "buttons" },
            s.lock_now ? button("Unlock", () => command(OP.LOCK, [0]), "main")
                       : button("Lock now", () => command(OP.LOCK, [1]), "main")));
        out.push(title("Extra time today"));
        out.push(h("div", { class: "buttons" },
            [15, 30, 60].map((m) => button("+" + m + " min", () => command(OP.BONUS, [m]))),
            s.bonus_s ? button("Take back", () => command(OP.BONUS, [0])) : null));
    }
    const pend = waiting(p);
    const failed = p.commands.filter((c) => c.done_at && c.result && Date.now() - Date.parse(c.done_at) < 3600e3);
    if (pend.length || failed.length) {
        out.push(title("Changes"));
        out.push(card(pend.map((c) => info(commandWords(c), "waiting")),
                      failed.map((c) => row(commandWords(c), h("span", { class: "value bad" },
                          c.result === -1000 ? "too old, not delivered" : "the phone refused")))));
    }
    const top = Math.max(60, ...s.days.map((d) => d.s));
    out.push(title("The last 7 days"));
    out.push(card(h("div", { class: "chart" }, s.days.map((d, i) =>
        h("div", { class: "bar" + (i === s.days.length - 1 ? " today" : "") },
            h("small", null, short(d.s)),
            h("i"),
            h("span", null, DAYS[d.wd] || ""))))));
    const bars = out[out.length - 1].querySelectorAll("i");
    s.days.forEach((d, i) => { bars[i].style.height = Math.max(2, Math.round(70 * d.s / top)) + "px"; });
    const used = s.apps.filter((a) => a.used_s >= 60).sort((a, b) => b.used_s - a.used_s);
    if (used.length) {
        out.push(title("Apps today"));
        out.push(card(used.map((a) => info(a.name, span(a.used_s)))));
    }
    return out;
}

function limitSelect(value, change) {
    const all = LIMITS.includes(value) ? LIMITS : [...LIMITS, value].sort((a, b) => a - b);
    const e = h("select", { onchange: () => change(Number(e.value)) },
                all.map((m) => h("option", { value: m, selected: m === value }, limitWords(m))));
    return e;
}

// What a field of the week shows for the day chosen; undefined: the days differ.
function same(week, field) {
    if (editDay >= 0)
        return week[editDay][field];
    return week.every((d) => d[field] === week[0][field]) ? week[0][field] : undefined;
}

function rulesPage(p) {
    const s = p.state;
    const out = [];
    const pick = (d, text) => button(text, () => { editDay = d; dirty = false; draw(); }, editDay === d ? "on" : "");
    out.push(title("Which days"));
    out.push(h("div", { class: "days week" }, pick(-1, "Every day"), WEEK.map((d) => pick(d, DAYS[d]))));

    const limit = same(s.week, "limit");
    const daily = limitSelect(limit === undefined ? -2 : limit, (m) => command(OP.DAY, [editDay, m]));
    if (limit === undefined)
        daily.options[0].textContent = "Differs by day";
    out.push(card(row("Screen time a day", daily)));

    const base = s.week[editDay >= 0 ? editDay : 1];
    const mixed = ["bed", "from", "until"].some((f) => same(s.week, f) === undefined);
    const bed = h("input", { type: "checkbox", checked: !!base.bed });
    const from = h("input", { type: "time", value: clock(base.from) });
    const until = h("input", { type: "time", value: clock(base.until) });
    const save = button("Save bedtime", () => {
        if (!from.value || !until.value || (bed.checked && from.value === until.value))
            return toast("Give two different times.");
        command(OP.BED, [editDay, bed.checked ? 1 : 0, minutesOf(from.value), minutesOf(until.value)]);
    }, "main");
    for (const e of [bed, from, until])
        e.addEventListener("input", () => { dirty = true; });
    out.push(title("Bedtime (for the evening of that day)"));
    out.push(card(row("Bedtime", bed), row("From", from), row("Until", until)));
    if (mixed)
        out.push(note("The days differ. Saving here sets them all the same."));
    out.push(h("div", { class: "buttons" }, save));

    out.push(title("Games"));
    out.push(card(row("All games together, a day", limitSelect(s.games_limit, (m) => command(OP.GAMES, [m])))));
    out.push(note("Changes show here once the phone has taken them."));
    return out;
}

function appsPage(p) {
    const choices = [["a", "Allowed"], ["w", "Always open"], ["b", "Blocked"],
                     ...[15, 30, 60, 120].map((m) => ["" + m, span(m * 60) + " a day"])];
    const rows = p.state.apps.map((a) => {
        const now = a.mode === 1 ? "b" : a.mode === 2 ? "w" : a.limit < 0 ? "a" : "" + a.limit;
        const all = choices.some(([v]) => v === now) ? choices : [...choices, [now, limitWords(a.limit) + " a day"]];
        const e = h("select", {
            onchange: () => {
                const v = e.value;
                command(OP.APP, v === "b" ? [1, -1] : v === "w" ? [2, -1] : v === "a" ? [0, -1] : [0, Number(v)],
                        a.name);
            },
        }, all.map(([v, t]) => h("option", { value: v, selected: v === now }, t)));
        return row(h("span", null, a.name, a.used_s >= 60
            ? h("div", { class: "dim" }, span(a.used_s) + " today") : null), e);
    });
    return [note("Always open: works even when the phone is locked. Clock and Family always do."), card(rows)];
}

function morePage(p) {
    const s = p.state;
    const out = [];
    if (s && s.has_pin) {
        out.push(title("Controls"));
        out.push(card(s.on ? sure("Switch the controls off", "Tap again to switch them off",
                                  () => command(OP.ON, [0]), "row")
                           : button("Switch the controls on", () => command(OP.ON, [1]), "row")));
    }
    out.push(title("If the PIN is forgotten, or something is stuck"));
    out.push(card(sure("Reset the controls", "Tap again: the PIN and every rule go",
                       () => command(OP.RESET), "row danger")));
    out.push(title("This account"));
    out.push(card(
        info("Signed in as", session.email),
        info("Parents linked to this phone", String(p.parents)),
        button("Link another phone", () => { adding = true; draw(); }, "row"),
        sure("Stop following this phone", "Tap again to stop", () => act(async () => {
            await call("fam_parent_leave", { p_device: p.device });
            view = "home";
        }, "Unlinked from your account."), "row danger"),
        button("Sign out", signOut, "row")));
    return out;
}

// --- drawing -------------------------------------------------------------------------------------

let drawn = 0;

function draw() {
    drawn = Date.now();
    const top = document.getElementById("top");
    const page = document.getElementById("page");
    const tabs = document.getElementById("tabs");
    const heading = (text) => top.replaceChildren(h("h1", null, text));
    tabs.hidden = true;
    if (!CONFIG) {
        heading("Go Family");
        page.replaceChildren(note("This copy has no server set up (config.js).", "bad"));
        return;
    }
    if (!session) {
        heading("Go Family");
        page.replaceChildren(...signPage());
        return;
    }
    if (!phones) {
        heading("Go Family");
        page.replaceChildren(note(loadError || "Looking...", loadError ? "bad" : "dim"),
                             button("Sign out", signOut, "plain"));
        return;
    }
    if (!phones.length || adding) {
        heading("Link a phone");
        page.replaceChildren(...linkPage());
        return;
    }
    const p = phone();
    const names = { home: "Today", rules: "Rules", apps: "Apps", more: "More" };
    heading(names[view]);
    const out = [];
    if (phones.length > 1)
        out.push(h("div", { class: "days" }, phones.map((q, i) =>
            button("Phone " + (i + 1), () => { chosen = i; dirty = false; draw(); }, q === p ? "on" : ""))));
    if (loadError)
        out.push(note(loadError + " Shown as of " + ago(new Date(fetched).toISOString()) + ".", "bad"));
    if (view !== "home" && view !== "more" && (!p.state || !p.state.has_pin))
        out.push(note(p.state ? "Set the parents' PIN on the phone first." : "Waiting for the phone's first check-in."));
    else
        out.push(...({ home: homePage, rules: rulesPage, apps: appsPage, more: morePage }[view])(p));
    if (view !== "home" && waiting(p).length)
        out.push(note(waiting(p).length + " change(s) waiting for the phone."));
    page.replaceChildren(...out);
    tabs.hidden = false;
    tabs.replaceChildren(...Object.entries(names).map(([v, t]) =>
        button(t, () => { view = v; dirty = false; window.scrollTo(0, 0); draw(); }, view === v ? "on" : "")));
}

try {
    session = JSON.parse(localStorage.getItem(SESSION));
} catch (e) {
    session = null;
}
draw();
load().then(draw);
setInterval(() => { if (!document.hidden && !busy) load(); }, 8000);
document.addEventListener("visibilitychange", () => { if (!document.hidden) load(); });
