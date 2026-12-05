// Go Family: the parents' page for LiteKern Go's family controls (docs/FAMILY-PLAN.md, phase 3).
// It signs a parent in, links the child's phone with the code it shows, shows how things stand
// there and leaves changes for it. The phone decides and enforces; the server is only a mailbox
// (server/family/schema.sql). No libraries, so the same files can go into an Android app.
"use strict";

const CONFIG = window.FAMILY_CONFIG || null;
const SESSION = "go-family-session";
const DAYS = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
const DAY_NAMES = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
const WEEK = [1, 2, 3, 4, 5, 6, 0];                       // Monday first
const OP = { ON: 3, DAY: 4, BED: 5, GAMES: 6, APP: 7, LOCK: 8, BONUS: 9, RESET: 100 };
const WHY = { 1: "Locked by a parent", 2: "Bedtime", 3: "Time's up for today",
              4: "Blocked", 5: "Its time is used up", 6: "The games' time is used up" };
const LIMITS = [-1, 0, 15, 30, 45, 60, 90, 120, 150, 180, 240, 300, 360, 480];

let session = null;
let phones = null;                  // fam_parent_overview(), null until it has arrived
let fetched = 0;
let view = "home";
let chosen = 0;                     // which phone, if there is more than one
let editDay = -1;                   // the day the rules are shown for, -1: every day
let shownDay = -1;                  // the bar picked in the week chart, -1: today
let allApps = false;                // Today lists every app used, not just the top few
const TOP_APPS = 4;
let adding = false;                 // linking another phone
let creating = false;               // making a new sign-in
let dirty = false;                  // something typed that a redraw would lose
let busy = false;
let loadError = "";
// Pop-ups, in the Android app only: what MainActivity.java offers the page.
const APP = window.GoFamilyApp || null;
let pushSent = "";                  // the address the server has for this sign-in
let pushAsked = false;

// --- little helpers ------------------------------------------------------------------------------

function h(tag, props, ...children) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(props || {})) {
        if (v === undefined || v === null || v === false)
            continue;
        if (k.startsWith("on"))
            e.addEventListener(k.slice(2), v);
        else if (k === "class" || k === "type" || k === "for" || k === "role" || k.startsWith("aria-"))
            e.setAttribute(k, v);
        else
            e[k] = v;
    }
    for (const c of children.flat(2))
        if (c !== null && c !== undefined && c !== false)
            e.append(c);                            // text goes in as text, never as HTML
    return e;
}

const card = (...rows) => h("div", { class: "card" }, ...rows);
const title = (text) => h("h2", null, text);
const button = (text, act, cls, glyph) => h("button", { type: "button", class: cls, onclick: act },
                                            glyph ? icon(glyph) : null, text);
const banner = (text) => h("div", { class: "banner" }, icon("bell"), h("span", null, text));

// A row of a grouped list: a tile, a name with a line under it, a value. With `act` it's a button.
function item(o) {
    const inside = [
        o.tile || (o.glyph ? h("span", { class: "tile" }, icon(o.glyph)) : null),
        h("span", { class: "grow" }, h("b", null, o.name),
            o.under ? h("small", { class: o.tone }, o.under) : null, o.extra),
        o.value ? h("span", { class: "value" }, o.value) : null,
        o.act ? icon("chevron", "go") : null,
    ];
    const cls = "row" + (o.danger ? " danger" : "");
    return o.act ? h("button", { type: "button", class: cls, onclick: o.act }, inside)
                 : h("div", { class: cls }, inside);
}

let toastTimer = 0;
function toast(text) {
    const t = document.getElementById("toast");
    t.hidden = true;
    t.textContent = text;
    t.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { t.hidden = true; }, 3800);
}

// The sheet that comes up from the bottom for a choice. It stays put while the page behind redraws.
const sheet = () => document.getElementById("sheet");
function closeSheet() {
    if (sheet().open)
        sheet().close();
}
function openSheet(heading, ...body) {
    sheet().replaceChildren(h("div", { class: "grab" }), h("h3", null, heading),
                            ...body.flat().filter(Boolean), button("Cancel", closeSheet, "quiet wide"));
    sheet().setAttribute("aria-label", typeof heading === "string" ? heading : "Choose");
    if (!sheet().open)
        sheet().showModal();
    sheet().scrollTop = 0;
}

// A list to pick one thing from.
function choose(heading, choices, now, pick, note) {
    openSheet(heading, note ? h("p", { class: "dim" }, note) : null,
        h("div", { class: "card", role: "radiogroup" }, choices.map(([value, text]) =>
            h("button", { type: "button", class: "row", role: "radio", "aria-checked": String(value === now),
                          onclick: () => { closeSheet(); if (value !== now) pick(value); } },
              text, value === now ? icon("check") : null))));
}

// For what can't be taken back.
function confirmSheet(heading, text, yes, act) {
    openSheet(heading, h("p", { class: "dim" }, text),
              button(yes, () => { closeSheet(); act(); }, "red wide"));
}

function span(seconds) {
    const m = Math.round(seconds / 60);
    if (m < 60)
        return m + " min";
    return Math.floor(m / 60) + " h" + (m % 60 ? " " + (m % 60) + " min" : "");
}

const tight = (s) => { const m = Math.round(s / 60); return m < 60 ? m + "m" : Math.floor(m / 60) + "h" + (m % 60 ? " " + (m % 60) + "m" : ""); };
const limitWords = (m) => m < 0 ? "No limit" : m === 0 ? "None at all" : span(m * 60);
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
    closeSheet();
    localStorage.removeItem(SESSION);
    pushSent = "";
    pushAsked = false;
    if (APP)
        APP.pushForget();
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
        registerPush();
    } catch (e) {
        loadError = e.message;
    }
    if (!dirty && !typing() && (JSON.stringify(phones) !== before || loadError || Date.now() - drawn > 55000))
        draw();
}

// Once a parent is signed in and linked: ask to be allowed pop-ups, and tell the server where to
// send them. The address may take a moment, so this is tried at each look until it has gone.
async function registerPush() {
    if (!APP || !session || !phones || !phones.length || APP.pushState() === "none")
        return;
    if (!pushAsked) {
        pushAsked = true;
        APP.pushAsk();
    }
    const token = APP.pushToken();
    if (!token || token === pushSent)
        return;
    pushSent = token;
    try {
        await call("fam_parent_push", { p_token: token, p_on: true });
    } catch (e) {
        pushSent = "";              // tried again at the next look
    }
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

const welcome = (glyph, line) => h("div", { class: "welcome" }, h("div", { class: "mark" }, icon(glyph)),
                                   h("p", { class: "dim" }, line));

function signPage() {
    const email = h("input", { type: "email", autocomplete: "username", required: true });
    const pass = h("input", { type: "password", autocomplete: creating ? "new-password" : "current-password",
                              required: true, minLength: 8 });
    const said = h("p", { class: "bad", role: "alert" });
    const go = h("button", { type: "submit", class: "main wide" }, creating ? "Create my sign-in" : "Sign in");
    const form = h("form", {
        class: "card pad",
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
            go.textContent = creating ? "Creating..." : "Signing in...";
            const body = { email: email.value.trim(), password: pass.value };
            try {
                const got = await post(creating ? "/auth/v1/signup" : "/auth/v1/token?grant_type=password", body);
                if (got && got.access_token) {
                    keep(got);
                    creating = dirty = false;
                    draw();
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
                    : e.code === "signup_disabled" ? "New sign-ins are switched off."
                    : e.message;
                go.disabled = false;
                go.textContent = creating ? "Create my sign-in" : "Sign in";
            }
        },
        oninput: () => { dirty = true; },
    },
        h("label", { class: "field" }, h("span", null, "Email"), email),
        h("label", { class: "field" }, h("span", null, "Password"), pass),
        go, said);
    return [welcome("shield", "Screen time and rules for your child's LiteKern Go phone."), form,
            h("div", { class: "center" }, button(creating ? "I have a sign-in already" : "New here? Create a sign-in",
                                                 () => { creating = !creating; dirty = false; draw(); }, "quiet"))];
}

function linkPage() {
    const code = h("input", { type: "text", class: "code", inputMode: "numeric", autocomplete: "one-time-code",
                              maxLength: 9, placeholder: "0000 0000", "aria-label": "The 8-digit code" });
    code.addEventListener("input", () => {
        const d = code.value.replace(/\D/g, "").slice(0, 8);
        code.value = d.length > 4 ? d.slice(0, 4) + " " + d.slice(4) : d;
        dirty = d.length > 0;
    });
    const link = (ev) => {
        ev.preventDefault();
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
        welcome("link", "One code links your account to the phone."),
        h("form", { class: "card pad", novalidate: true, onsubmit: link },
            h("ol", { class: "steps" },
                h("li", null, "On their phone, open Family"),
                h("li", null, "Parent controls, then your PIN"),
                h("li", null, "Parents' phones, then Show a linking code")),
            code,
            h("p", null),
            h("button", { type: "submit", class: "main wide" }, "Link the phone")),
        h("div", { class: "center" }, adding ? button("Cancel", () => { adding = dirty = false; draw(); }, "quiet")
                                             : button("Sign out", signOut, "quiet")),
    ];
}

function signOut() {
    const token = session.access, address = pushSent;
    drop();
    draw();
    const off = address ? post("/rest/v1/rpc/fam_parent_push", { p_token: address, p_on: false }, token) : Promise.resolve();
    off.catch(() => {}).then(() => post("/auth/v1/logout?scope=local", {}, token)).catch(() => {});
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

const pendingOne = (p, op, app) => waiting(p).find((c) => c.op === op && (app === undefined || c.app === app));

function ring(s) {
    const ns = "http://www.w3.org/2000/svg";
    const make = (tag, attrs) => {
        const e = document.createElementNS(ns, tag);
        for (const [k, v] of Object.entries(attrs))
            e.setAttribute(k, v);
        return e;
    };
    const R = 100, C = 2 * Math.PI * R;
    const limited = s.on && s.has_pin && !s.locked && s.left_s >= 0;
    const part = s.locked ? 1 : limited ? s.today_s / Math.max(1, s.today_s + s.left_s) : 1;
    const svg = make("svg", { viewBox: "0 0 224 224", "aria-hidden": "true" });
    const paint = make("linearGradient", { id: "ringfill", x1: "0", y1: "1", x2: "1", y2: "0" });
    paint.append(make("stop", { offset: "0", "stop-color": "#2273e0" }), make("stop", { offset: "1", "stop-color": "#35c8a0" }));
    const defs = make("defs", {});
    defs.append(paint);
    svg.append(defs, make("circle", { class: "track", cx: 112, cy: 112, r: R }));
    if (part > 0.004)
        svg.append(make("circle", { class: "fill", cx: 112, cy: 112, r: R, "stroke-dasharray": C,
                                    "stroke-dashoffset": C * (1 - Math.min(1, part)) }));
    return h("div", { class: "ring" + (s.locked ? " locked" : limited ? "" : " idle") }, svg,
        h("div", { class: "middle" },
            h("strong", null, tight(s.today_s)),
            h("small", null, limited ? "of " + tight(s.today_s + s.left_s) + " today" : "used today")));
}

function askCard(r) {
    const answer = (m) => act(() => call("fam_parent_answer", { p_request: r.id, p_minutes: m })
        .then((first) => { if (!first) throw new Error("It was answered already."); }),
        m ? "Sent " + m + " minutes." : "Said no.");
    return h("section", { class: "card ask pad" },
        h("div", { class: "head" }, h("span", { class: "tile" }, icon("bell")),
            h("div", null, h("b", null, "Asking for " + requestWords(r)), h("div", { class: "dim" }, ago(r.created_at)))),
        h("div", { class: "chips" }, [15, 30, 60].map((m) => button("+" + m + " min", () => answer(m), "main"))),
        h("p", null),
        h("div", { class: "chips" }, button("Not now", () => answer(0))));
}

function weekCard(s) {
    const top = Math.max(60, ...s.days.map((d) => d.s));
    const last = s.days.length - 1;
    const at = shownDay >= 0 && shownDay <= last ? shownDay : last;
    const bars = s.days.map((d, i) => {
        const stick = h("i");
        stick.style.height = Math.max(6, Math.round(88 * d.s / top)) + "px";
        return h("button", { type: "button", "aria-pressed": String(i === at),
                             "aria-label": (DAY_NAMES[d.wd] || "") + ": " + span(d.s),
                             onclick: () => { shownDay = i; draw(); } }, stick, h("span", null, DAYS[d.wd] || ""));
    });
    return card(
        h("div", { class: "weekhead" },
            h("b", null, at === last ? "Today" : DAY_NAMES[s.days[at].wd] || ""),
            h("span", { class: "dim" }, span(s.days[at].s))),
        h("div", { class: "week" }, bars));
}

function homePage(p) {
    const s = p.state;
    const out = open(p).map(askCard);
    if (!s) {
        out.push(h("div", { class: "waiting" }, icon("wait", "spin"),
                   h("div", null, "Waiting for the phone's first check-in.", h("br"), "It needs to be on, with Wi-Fi.")));
        return out;
    }
    const controls = s.has_pin && s.on;
    const state = !s.has_pin ? ["warn", "unlock", "No PIN set"] : !s.on ? ["warn", "power", "Controls are off"]
                : s.locked ? ["bad", "lock", WHY[s.locked]]
                : s.bonus_s ? ["good", "clock", span(s.bonus_s) + " extra"] : ["good", "unlock", "Open"];
    const lockWait = pendingOne(p, OP.LOCK);
    const main = !controls ? (s.has_pin ? button("Switch the controls on", () => command(OP.ON, [1]), "main wide", "power") : null)
        : lockWait ? h("button", { type: "button", class: "wide", disabled: true }, icon("wait", "spin"),
                       (lockWait.a ? "Locking" : "Unlocking") + ", waiting for the phone")
        : s.lock_now ? button("Unlock the phone", () => command(OP.LOCK, [0]), "main wide", "unlock")
        : button("Lock the phone now", () => command(OP.LOCK, [1]), "main wide", "lock");
    out.push(h("section", { class: "card hero" },
        h("div", { class: "glance" }, ring(s),
            h("div", { class: "say" },
                h("span", { class: "pill " + state[0] }, icon(state[1]), state[2]),
                controls && !s.locked && s.left_s >= 0 ? h("p", { class: "dim" }, span(s.left_s) + " left") : null)),
        main));
    if (!s.has_pin)
        out.push(banner("Nothing is limited yet. Set a parents' PIN on the phone: Family, then Parent controls."));
    out.push(...appsToday(s));
    if (controls) {
        out.push(title("Extra time today"));
        out.push(h("div", { class: "chips" },
            [15, 30, 60].map((m) => button("+" + m + " min", () => command(OP.BONUS, [m])))));
        if (s.bonus_s)
            out.push(h("div", { class: "center" }, button("Take the extra time back", () => command(OP.BONUS, [0]), "quiet")));
    }
    const pend = waiting(p);
    const failed = p.commands.filter((c) => c.done_at && c.result && Date.now() - Date.parse(c.done_at) < 3600e3);
    if (pend.length || failed.length) {
        out.push(title("On the way"));
        out.push(card(pend.map((c) => item({ glyph: "clock", name: commandWords(c), under: "Waiting for the phone" })),
                      failed.map((c) => item({ glyph: "bell", name: commandWords(c), tone: "off",
                          under: c.result === -1000 ? "Too old, not delivered" : "The phone refused it" }))));
    }
    out.push(title("This week"));
    out.push(weekCard(s));
    return out;
}

// What was used today, longest first: the top few, and the rest on a tap. Near the top of Today.
function appsToday(s) {
    const used = s.apps.filter((a) => a.used_s >= 60).sort((a, b) => b.used_s - a.used_s);
    const rows = (allApps ? used : used.slice(0, TOP_APPS)).map((a) => {
        const fill = h("i");
        fill.style.width = Math.max(4, Math.round(100 * a.used_s / used[0].used_s)) + "%";
        return item({ tile: appTile(a.name), name: a.name, value: span(a.used_s),
                      extra: h("span", { class: "meter" }, fill) });
    });
    if (used.length > TOP_APPS)
        rows.push(h("button", { type: "button", class: "wide quiet", "aria-expanded": String(allApps),
                                onclick: () => { allApps = !allApps; draw(); } },
                    allApps ? "Show fewer" : "Show all " + used.length));
    return [title("Apps today"),
            used.length ? card(rows) : card(item({ glyph: "apps", name: "No app used for a minute yet" }))];
}

// What a field of the week shows for the day chosen; undefined: the days differ.
function same(week, field) {
    if (editDay >= 0)
        return week[editDay][field];
    return week.every((d) => d[field] === week[0][field]) ? week[0][field] : undefined;
}

const dayWords = () => editDay < 0 ? "every day" : "on " + DAY_NAMES[editDay] + "s";

function limitSheet(heading, now, pick, note) {
    const all = LIMITS.includes(now) || now === undefined ? LIMITS : [...LIMITS, now].sort((a, b) => a - b);
    openSheet(heading, note ? h("p", { class: "dim" }, note) : null,
        h("div", { class: "grid", role: "radiogroup" }, all.map((m) =>
            h("button", { type: "button", class: m < 0 ? "full" : "", role: "radio", "aria-checked": String(m === now),
                          onclick: () => { closeSheet(); if (m !== now) pick(m); } }, limitWords(m)))));
}

function bedSheet(s) {
    const base = s.week[editDay >= 0 ? editDay : 1];
    const mixed = ["bed", "from", "until"].some((f) => same(s.week, f) === undefined);
    const on = h("input", { type: "checkbox", class: "switch", role: "switch", checked: !!base.bed, "aria-label": "Bedtime" });
    const from = h("input", { type: "time", value: clock(base.from), "aria-label": "From" });
    const until = h("input", { type: "time", value: clock(base.until), "aria-label": "Until" });
    const day = editDay;
    openSheet("Bedtime " + dayWords(),
        h("p", { class: "dim" }, mixed ? "The days differ now. Saving sets them all the same."
                                      : "It starts on that evening and can run into the next morning."),
        card(h("label", { class: "row" }, h("span", { class: "grow" }, h("b", null, "Bedtime")), on),
             h("label", { class: "row" }, h("span", { class: "grow" }, "From"), from),
             h("label", { class: "row" }, h("span", { class: "grow" }, "Until"), until)),
        button("Save", () => {
            if (!from.value || !until.value || (on.checked && from.value === until.value))
                return toast("Give two different times.");
            closeSheet();
            command(OP.BED, [day, on.checked ? 1 : 0, minutesOf(from.value), minutesOf(until.value)]);
        }, "main wide"));
}

function rulesPage(p) {
    const s = p.state;
    const pick = (d, text, label) => h("button", { type: "button", "aria-pressed": String(editDay === d),
        "aria-label": label, onclick: () => { editDay = d; draw(); } }, text);
    const limit = same(s.week, "limit");
    const bed = same(s.week, "bed"), from = same(s.week, "from"), until = same(s.week, "until");
    const bedWords = bed === undefined || (bed && (from === undefined || until === undefined)) ? "Differs by day"
                   : bed ? clock(from) + " to " + clock(until) : "Off";
    const sent = (op) => pendingOne(p, op) ? "Waiting for the phone" : "";
    const day = editDay;
    return [
        h("div", { class: "segments", role: "group", "aria-label": "Which day" },
            pick(-1, "All", "Every day"), WEEK.map((d) => pick(d, DAYS[d].slice(0, 2), DAY_NAMES[d]))),
        h("p", { class: "dim" }, "Rules " + dayWords()),
        card(
            item({ glyph: "clock", name: "Screen time", tone: "pending", under: sent(OP.DAY) || null,
                   value: limit === undefined ? "Differs" : limitWords(limit),
                   act: () => limitSheet("Screen time " + dayWords(), limit, (m) => command(OP.DAY, [day, m])) }),
            item({ glyph: "moon", name: "Bedtime", tone: "pending", under: sent(OP.BED), value: bedWords,
                   act: () => bedSheet(s) })),
        title("Games"),
        card(item({ glyph: "games", name: "All games together", tone: sent(OP.GAMES) ? "pending" : undefined,
                    under: sent(OP.GAMES) || "A day, the same every day", value: limitWords(s.games_limit),
                    act: () => limitSheet("Games, a day", s.games_limit, (m) => command(OP.GAMES, [m])) })),
    ];
}

function appRow(p, a) {
    const now = a.mode === 1 ? "b" : a.mode === 2 ? "w" : a.limit < 0 ? "a" : "" + a.limit;
    const words = a.mode === 1 ? "Blocked" : a.mode === 2 ? "Always open"
                : a.limit < 0 ? "Allowed" : limitWords(a.limit) + " a day";
    const wait = pendingOne(p, OP.APP, a.name);
    const used = a.used_s >= 60 ? span(a.used_s) + " today" : "";
    return item({
        tile: appTile(a.name), name: a.name,
        under: wait ? "Waiting for the phone" : used, tone: wait ? "pending" : undefined,
        value: h("span", { class: a.mode === 1 ? "bad" : "" }, words),
        act: () => {
            const choices = [["a", "Allowed"], ["w", "Always open"], ["b", "Blocked"],
                             ...[15, 30, 60, 120].map((m) => ["" + m, span(m * 60) + " a day"])];
            if (!choices.some(([v]) => v === now))
                choices.push([now, words]);
            choose([appTile(a.name), a.name], choices, now, (v) =>
                command(OP.APP, v === "b" ? [1, -1] : v === "w" ? [2, -1] : v === "a" ? [0, -1] : [0, Number(v)], a.name),
                "Always open means it works even while the phone is locked.");
        },
    });
}

function appsPage(p) {
    const by = (game) => p.state.apps.filter((a) => !a.fixed && !!a.game === game)    // fixed: takes no rules.sort((a, b) => a.name.localeCompare(b.name));
    return [
        title("Games"), card(by(true).map((a) => appRow(p, a))),
        title("Everything else"), card(by(false).map((a) => appRow(p, a))),
        h("p", { class: "dim" }, "Clock and Family are always open."),
    ];
}

function morePage(p) {
    const s = p.state;
    const out = [];
    if (s && s.has_pin) {
        out.push(title("The phone"));
        out.push(card(
            s.on ? item({ glyph: "power", name: "Switch the controls off", under: "The rules are kept",
                          act: () => confirmSheet("Switch the controls off?", "Nothing will be limited until they're on again.",
                                                  "Switch them off", () => command(OP.ON, [0])) })
                 : item({ glyph: "power", name: "Switch the controls on", act: () => command(OP.ON, [1]) }),
            item({ glyph: "reset", name: "Reset the controls", under: "For a forgotten PIN, or if something is stuck",
                   danger: true, act: () => confirmSheet("Reset the controls?",
                       "The parents' PIN and every rule are wiped on the phone. Screen time counts stay.",
                       "Reset them", () => command(OP.RESET)) })));
    }
    if (APP) {
        const push = APP.pushState();
        out.push(title("Pop-ups"));
        out.push(card(item({ glyph: "bell", name: "When they ask for more time",
            under: push === "none" ? "Not set up in this copy of the app" : null,
            value: push === "on" ? "On" : "Off", act: push === "none" ? null : () => APP.pushSettings() })));
    }
    out.push(title("Your account"));
    out.push(card(
        item({ glyph: "mail", name: "Signed in as", under: session.email }),
        item({ glyph: "people", name: "Parents linked", value: String(p.parents) }),
        item({ glyph: "link", name: "Link another phone", act: () => { adding = true; draw(); } }),
        item({ glyph: "unlink", name: "Stop following this phone", danger: true,
               act: () => confirmSheet("Stop following this phone?",
                   "You'll need a new code from the phone to see it again.", "Stop following",
                   () => act(async () => {
                       await call("fam_parent_leave", { p_device: p.device });
                       view = "home";
                   }, "Unlinked from your account.")) }),
        item({ glyph: "signout", name: "Sign out", act: signOut })));
    return out;
}

// --- drawing -------------------------------------------------------------------------------------

let drawn = 0;
let shown = "";                     // the page on screen: a new one comes in with a short rise

function draw() {
    drawn = Date.now();
    const top = document.getElementById("top");
    const page = document.getElementById("page");
    const tabs = document.getElementById("tabs");
    const put = (key, heading, under, ...children) => {
        page.className = key === shown ? "" : "enter";
        if (key !== shown)
            window.scrollTo(0, 0);      // a new page starts at its top, wherever the keyboard left the last one
        shown = key;
        top.replaceChildren(h("h1", null, heading), under || h("p", null));
        page.replaceChildren(...children.flat().filter(Boolean));
    };
    tabs.hidden = true;
    if (!CONFIG)
        return put("none", "Go Family", null, banner("This copy has no server set up (config.js)."));
    if (!session)
        return put("sign" + creating, "Go Family", null, signPage());
    if (!phones)
        return put("load", "Go Family", null,
            h("div", { class: "waiting" }, loadError ? icon("bell") : icon("wait", "spin"), loadError || "Looking..."),
            h("div", { class: "center" }, button("Sign out", signOut, "quiet")));
    if (!phones.length || adding)
        return put("link", "Link a phone", null, linkPage());
    const p = phone();
    const names = { home: "Today", rules: "Rules", apps: "Apps", more: "More" };
    const stale = !p.seen_at || Date.now() - Date.parse(p.seen_at) > 11 * 60e3;
    const status = h("div", { class: "status" + (stale || loadError ? " stale" : "") }, h("i"),
        loadError ? "Offline, shown as of " + ago(new Date(fetched).toISOString())
                  : "Phone checked in " + ago(p.seen_at));
    const out = [];
    if (phones.length > 1)
        out.push(h("div", { class: "segments" }, phones.map((q, i) => h("button", {
            type: "button", "aria-pressed": String(q === p), onclick: () => { chosen = i; draw(); } }, "Phone " + (i + 1)))));
    if (loadError)
        out.push(banner(loadError));
    else if (stale && p.state)
        out.push(banner("The phone hasn't been heard from. Changes wait until it's on with Wi-Fi."));
    if ((view === "rules" || view === "apps") && (!p.state || !p.state.has_pin))
        out.push(banner(p.state ? "Set the parents' PIN on the phone first." : "Waiting for the phone's first check-in."));
    else
        out.push(...({ home: homePage, rules: rulesPage, apps: appsPage, more: morePage }[view])(p));
    put(view + p.device, names[view], status, out);
    tabs.hidden = false;
    tabs.replaceChildren(...Object.entries(names).map(([v, t]) => h("button", {
        type: "button", "aria-current": view === v ? "page" : false,
        onclick: () => { view = v; shownDay = -1; window.scrollTo(0, 0); draw(); },
    }, icon(v === "home" ? "today" : v), t)));
}

// The Android app's Back button: closes or goes back a step; false when there's nowhere left to go.
function goBack() {
    if (sheet().open)
        closeSheet();
    else if (session && adding)
        adding = false;
    else if (!session && creating)
        creating = false;
    else if (session && view !== "home") {
        view = "home";
        shownDay = -1;
        window.scrollTo(0, 0);
    } else
        return false;
    draw();
    return true;
}

sheet().addEventListener("click", (e) => {           // a tap beside the sheet closes it
    const r = sheet().getBoundingClientRect();
    if (e.target === sheet() && (e.clientY < r.top || e.clientX < r.left || e.clientX > r.right || e.clientY > r.bottom))
        closeSheet();
});

try {
    session = JSON.parse(localStorage.getItem(SESSION));
} catch (e) {
    session = null;
}
draw();
load().then(draw);
setInterval(() => { if (!document.hidden && !busy) load(); }, 8000);
document.addEventListener("visibilitychange", () => {
    if (!document.hidden)
        load().then(() => { if (!dirty && !typing()) draw(); });     // pop-ups may have been switched
});
