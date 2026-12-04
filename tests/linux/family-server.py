#!/usr/bin/env python3
"""A made-up family server for the tests (the real one: server/family/schema.sql).

  family-server.py PORTFILE LOG [--link] [--command OP,A,B,C,D,APP]... [--lose-first-done]
                                [--answer MINUTES] [--unknown-phone] [--linked]

  PORTFILE   written with the port it listens on
  LOG        a line for each call
  --link     once a code has been asked for, the next check-in has a parent linked
  --command  left for the phone, once a parent is linked, until it says it's done
  --lose-first-done   the first "done" is dropped, so the command is sent again
  --linked   a parent is linked from the start (--command and --answer do this too)
  --answer   what a parent answers to "ask for more time"
"""
import json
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
    elif opt[i] == "--answer":
        answer = int(opt[i + 1])
        i += 1
    i += 1
link, lose, unknown = "--link" in opt, "--lose-first-done" in opt, "--unknown-phone" in opt
if commands and not link:
    parents = [PARENT]
if answer is not None or "--linked" in opt:
    parents = [PARENT]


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
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        global parents, coded, asked, lost, commands, unknown
        rpc = self.path.rsplit("/", 1)[-1]
        try:
            q = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))))
        except ValueError:
            log(rpc + " not json")
            return self.reply(400, {})
        if self.headers.get("apikey") != "test-public-key":
            log(rpc + " wrong key")
            return self.reply(401, {})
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
            if 7 in (q.get("p_seen") or []):
                log("seen 7")
                asked = None
            s = q.get("p_state") or {}
            log("sync on=%s locked=%s apps=%d" % (s.get("on"), s.get("locked"), len(s.get("apps") or [])))
            answers = [dict(asked, minutes=answer)] if asked and answer is not None else []
            return self.reply(200, {"parents": parents, "commands": commands if parents else [], "answers": answers})
        return self.reply(404, {})


srv = HTTPServer(("127.0.0.1", 0), H)
with open(portfile, "w") as f:
    f.write("%d\n" % srv.server_port)
srv.serve_forever()
