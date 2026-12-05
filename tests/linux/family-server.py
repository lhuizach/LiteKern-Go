#!/usr/bin/env python3
"""A made-up family server for the tests (the real one: server/family/schema.sql).

  family-server.py PORTFILE LOG [--link] [--command OP,A,B,C,D,APP]... [--lose-first-done]
                                [--answer MINUTES] [--unknown-phone] [--linked] [--page DIR [--port N]]

  PORTFILE   written with the port it listens on
  LOG        a line for each call
  --link     once a code has been asked for, the next check-in has a parent linked
  --command  left for the phone, once a parent is linked, until it says it's done
  --lose-first-done   the first "done" is dropped, so the command is sent again
  --linked   a parent is linked from the start (--command and --answer do this too)
  --page     also serve the parents' page (server/family/app) from DIR, and play the parents' side:
             any sign-in works (an address with "confirm" in it has to be confirmed first), the
             code is always 12345678
  --answer   what a parent answers to "ask for more time"
"""
import datetime
import json
import os
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer

DEVICE = "11111111-2222-3333-4444-555555555555"
PARENT = "mum@test.invalid"

args = sys.argv[1:]
portfile, logfile = args[0], args[1]
opt = args[2:]
commands, answer, parents, coded, asked, lost = [], None, [], False, None, False
i = 0
while i < len(opt):
    if opt[i] == "--command":
        v = opt[i + 1].split(",")
        commands.append({"id": len(commands) + 1, "op": int(v[0]), "a": int(v[1]), "b": int(v[2]), "c": int(v[3]),
                         "d": int(v[4]), "app": v[5] if len(v) > 5 else ""})
        i += 1
    elif opt[i] in ("--page", "--port"):
        i += 1
    elif opt[i] == "--answer":
        answer = int(opt[i + 1])
        i += 1
    i += 1
link, lose, unknown = "--link" in opt, "--lose-first-done" in opt, "--unknown-phone" in opt
if commands and not link:
    parents = [PARENT]
if answer is not None or "--linked" in opt:
    parents = [PARENT]
page = opt[opt.index("--page") + 1] if "--page" in opt else None
port = int(opt[opt.index("--port") + 1]) if "--port" in opt else 0
# the parents' side
state, seen_at, history, requests, users = None, None, [], [], {}
made = len(commands)
ICONS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "icons")
TYPES = {".html": "text/html", ".png": "image/png", ".ttf": "font/ttf", ".js": "text/javascript", ".css": "text/css"}


def now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()


def session(email):
    token = "token-%d" % (len(users) + 1)
    users[token] = email
    return {"access_token": token, "refresh_token": email, "expires_in": 3600, "user": {"email": email}}


def log(line):
    with open(logfile, "a") as f:
        f.write("server: " + line + "\n")


class H(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def reply(self, status, body):
        data = json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.cors()
        self.end_headers()
        self.wfile.write(data)

    # The Android app's page has an address of its own, so its calls come from elsewhere (as to the real server).
    def cors(self):
        if self.headers.get("Origin"):
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Access-Control-Allow-Headers", "apikey, authorization, content-type")
            self.send_header("Access-Control-Allow-Methods", "GET, POST")
            self.send_header("Access-Control-Allow-Private-Network", "true")

    def do_OPTIONS(self):
        self.send_response(204)
        self.cors()
        self.end_headers()

    def do_GET(self):
        name = self.path.split("?")[0].lstrip("/") or "index.html"
        if not page or ".." in name or name.startswith(".") or name.count("/") > name.startswith(("fonts/", "appicons/")):
            return self.reply(404, {})
        if name == "config.js":
            data = ('window.FAMILY_CONFIG = { url: "http://127.0.0.1:%d", key: "test-public-key" };\n'
                    % self.server.server_port).encode()
        else:
            path = os.path.join(ICONS, name[9:]) if name.startswith("appicons/") else os.path.join(page, name)
            if not os.path.isfile(path):
                return self.reply(404, {})
            with open(path, "rb") as f:
                data = f.read()
        self.send_response(200)
        self.send_header("Content-Type", TYPES.get(os.path.splitext(name)[1], "text/plain") + "; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def parent(self, rpc, q):
        global parents, made
        if rpc == "signup":
            if "confirm" in q["email"]:
                return self.reply(200, {"email": q["email"]})
            return self.reply(200, session(q["email"]))
        if rpc.startswith("token?grant_type=password"):
            if q["password"] == "wrong":
                return self.reply(400, {"error_code": "invalid_credentials", "msg": "Invalid login credentials"})
            return self.reply(200, session(q["email"]))
        if rpc.startswith("token?grant_type=refresh_token"):
            return self.reply(200, session(q["refresh_token"]))
        if rpc.startswith("logout"):
            return self.reply(200, {})
        email = users.get(self.headers.get("Authorization", "")[7:])
        if not email:
            return self.reply(401, {"message": "JWT expired"})
        if rpc == "fam_parent_push":
            log("parent: pop-ups %s for %s" % ("on" if q["p_on"] else "off", q["p_token"]))
            return self.reply(200, None)
        if rpc == "fam_parent_link":
            if q["p_code"] != "12345678":
                log("parent: wrong code")
                return self.reply(200, {"ok": False, "why": "code"})
            if email not in parents:
                parents.append(email)
            log("parent: linked")
            return self.reply(200, {"ok": True, "device": DEVICE})
        if email not in parents:
            if rpc == "fam_parent_overview":
                return self.reply(200, [])
            return self.reply(403, {"message": "not linked to this phone"})
        if rpc == "fam_parent_overview":
            return self.reply(200, [{"device": DEVICE, "seen_at": seen_at, "state": state, "parents": len(parents),
                                     "commands": history[::-1][:20], "requests": requests[::-1][:20]}])
        if rpc == "fam_parent_command":
            made += 1
            c = {"id": made, "op": q["p_op"], "app": q["p_app"]}
            c.update((k, q["p_" + k]) for k in "abcd")
            commands.append(c)
            history.append(dict(c, created_at=now(), done_at=None, result=None))
            log("parent: command %d: %d %d %d %d %s" % (c["op"], c["a"], c["b"], c["c"], c["d"], c["app"]))
            return self.reply(200, made)
        if rpc == "fam_parent_answer":
            for r in requests:
                if r["id"] == q["p_request"] and not r["answered_at"]:
                    r.update(answered_at=now(), minutes=q["p_minutes"])
                    if asked and asked["id"] == r["id"]:
                        asked["minutes"] = q["p_minutes"]
                    log("parent: answer %d" % q["p_minutes"])
                    return self.reply(200, True)
            return self.reply(200, False)
        if rpc == "fam_parent_leave":
            parents.remove(email)
            log("parent: left")
            return self.reply(200, None)
        return self.reply(404, {})

    def do_POST(self):
        global parents, coded, asked, lost, commands, unknown, state, seen_at
        rpc = self.path.rsplit("/", 1)[-1]
        try:
            q = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))))
        except ValueError:
            log(rpc + " not json")
            return self.reply(400, {})
        if self.headers.get("apikey") != "test-public-key":
            log(rpc + " wrong key")
            return self.reply(401, {})
        if page and (self.path.startswith("/auth/v1/") or rpc.startswith("fam_parent_")):
            return self.parent(self.path.split("/auth/v1/")[-1] if "/auth/v1/" in self.path else rpc, q)
        if rpc == "fam_phone_register":
            log("register secret=%d" % len(q["p_secret"]))
            return self.reply(200, DEVICE)
        if unknown:
            unknown = False
            log(rpc + " unknown phone")
            return self.reply(403, {})
        if q.get("p_device") != DEVICE or len(q.get("p_secret", "")) < 32:
            log(rpc + " not this phone")
            return self.reply(403, {})
        if rpc == "fam_phone_code":
            coded = True
            log("code")
            return self.reply(200, {"code": "12345678", "seconds": 600})
        if rpc == "fam_phone_unlink":
            parents, coded = [], False
            log("unlink")
            return self.reply(200, None)
        if rpc == "fam_phone_ask":
            asked = {"id": 7, "reason": q["p_reason"], "app": q["p_app"]}
            requests.append({"id": 7, "reason": q["p_reason"], "app": q["p_app"], "created_at": now(),
                             "answered_at": None, "minutes": None})
            log("ask reason=%d app=%s" % (q["p_reason"], q["p_app"]))
            return self.reply(200, 7)
        if rpc == "fam_phone_sync":
            if link and coded:
                parents, coded = [PARENT], False
            done = q.get("p_done") or []
            if done and lose and not lost:
                lost, done = True, []
                log("lost a done")
            for d in done:
                log("done id=%d result=%d" % (d["id"], d["result"]))
                commands = [c for c in commands if c["id"] != d["id"]]
                for c in history:
                    if c["id"] == d["id"] and not c["done_at"]:
                        c.update(done_at=now(), result=d["result"])
            if 7 in (q.get("p_seen") or []):
                log("seen 7")
                asked = None
            s = q.get("p_state") or {}
            state, seen_at = s or state, now()
            log("sync on=%s locked=%s apps=%d" % (s.get("on"), s.get("locked"), len(s.get("apps") or [])))
            for a in s.get("apps") or []:
                if a.get("used_s"):
                    log("used %s%s" % (a["name"], " (takes no rules)" if a.get("fixed") else ""))
            answers = []
            if asked and (answer is not None or "minutes" in asked):
                answers = [dict(asked, minutes=asked.get("minutes", answer))]
            return self.reply(200, {"parents": parents, "commands": commands if parents else [], "answers": answers})
        return self.reply(404, {})


srv = HTTPServer(("127.0.0.1", port), H)
with open(portfile, "w") as f:
    f.write("%d\n" % srv.server_port)
srv.serve_forever()
