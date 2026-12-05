// Tries the pop-up sender (supabase/functions/fam-push/push.js) against a made-up database and a
// made-up Google, with a key made for the run:   node server/family/push-test.mjs
import { handle } from "./supabase/functions/fam-push/push.js";

const pair = await crypto.subtle.generateKey(
    { name: "RSASSA-PKCS1-v1_5", modulusLength: 2048, publicExponent: new Uint8Array([1, 0, 1]), hash: "SHA-256" },
    true, ["sign", "verify"]);
const pem = "-----BEGIN PRIVATE KEY-----\n" +
    Buffer.from(await crypto.subtle.exportKey("pkcs8", pair.privateKey)).toString("base64").match(/.{1,64}/g).join("\n") +
    "\n-----END PRIVATE KEY-----\n";
const env = {
    SUPABASE_URL: "https://db.invalid",
    SUPABASE_SECRET_KEYS: JSON.stringify({ default: "sb_secret_test" }),
    FCM_SERVICE_ACCOUNT_B64: Buffer.from(JSON.stringify(
        { client_email: "sender@test.invalid", private_key: pem, project_id: "test-project" })).toString("base64"),
};

let failures = 0;
const check = (ok, what) => { console.log((ok ? "PASS  " : "FAIL  ") + what); failures += ok ? 0 : 1; };

function world(take) {
    const seen = [];
    const answer = (body, status = 200) => new Response(JSON.stringify(body), { status });
    const net = async (url, o) => {
        seen.push({ url, ...o });
        if (url.endsWith("/fam_push_take"))
            return answer(take);
        if (url.endsWith("/fam_push_gone"))
            return new Response(null, { status: 204 });
        if (url.startsWith("https://oauth2.googleapis.com/"))
            return answer({ access_token: "made-up-access" });
        return JSON.parse(o.body).message.token === "dead" ? answer({}, 404) : answer({ name: "x" });
    };
    return { seen, net };
}

const ask = (body, method = "POST") =>
    new Request("https://fn.invalid", { method, body: method === "POST" ? body : undefined });

let w = world({ reason: 5, app: "Snake", tokens: ["alive", "dead"] });
let res = await handle(ask('{"request": 7}'), env, w.net);
check(res.status === 200 && (await res.json()).sent === 1, "one pop-up sent, one address dead");
const db = w.seen[0];
check(db.url === "https://db.invalid/rest/v1/rpc/fam_push_take" && db.headers.apikey === "sb_secret_test" &&
      !db.headers.authorization && JSON.parse(db.body).p_request === 7, "the database is asked with the server key");
const jwt = new URLSearchParams(w.seen[1].body).get("assertion").split(".");
check(await crypto.subtle.verify("RSASSA-PKCS1-v1_5", pair.publicKey, Buffer.from(jwt[2], "base64url"),
                                 new TextEncoder().encode(jwt[0] + "." + jwt[1])), "the note to Google is signed with the key");
const claims = JSON.parse(Buffer.from(jwt[1], "base64url"));
check(claims.iss === "sender@test.invalid" && claims.scope.endsWith("/firebase.messaging") &&
      claims.exp - claims.iat <= 3600, "... for Firebase messaging only, short-lived");
const msg = w.seen[2];
const m = JSON.parse(msg.body).message;
check(msg.url === "https://fcm.googleapis.com/v1/projects/test-project/messages:send" &&
      msg.headers.authorization === "Bearer made-up-access", "the message goes to the project");
check(m.notification.title === "Asking for more time for Snake" && m.android.notification.channel_id === "asks" &&
      m.android.priority === "HIGH", "it says what is asked, on the pop-up channel");
check(w.seen.some((s) => s.url.endsWith("/fam_push_gone") && JSON.parse(s.body).p_token === "dead"),
      "the dead address is dropped");

w = world(null);
res = await handle(ask('{"request": 7}'), env, w.net);
check((await res.json()).sent === 0 && w.seen.length === 1, "an old or used request sends nothing");

w = world(null);
res = await handle(ask('{"request": 7}'), { ...env, FCM_SERVICE_ACCOUNT_B64: "" }, w.net);
check(res.status === 503 && !w.seen.length, "without the Firebase key nothing is used up");

for (const [req, status, what] of [[ask('{"request": "7"}'), 400, "text for a number"], [ask("nonsense"), 400, "nonsense"],
                                   [ask('{"request": -1}'), 400, "a negative number"], [ask(null, "GET"), 405, "a GET"]]) {
    w = world(null);
    res = await handle(req, env, w.net);
    check(res.status === status && !w.seen.length, "refused: " + what);
}

w = world({ reason: 3, app: "", tokens: ["alive"] });
res = await handle(ask('{"request": 7}'), { ...env, SUPABASE_SECRET_KEYS: "", SUPABASE_SERVICE_ROLE_KEY: "eyJold" }, w.net);
check(w.seen[0].headers.authorization === "Bearer eyJold", "the old kind of server key works too");

console.log(failures ? failures + " failed" : "all passed");
process.exit(failures ? 1 : 0);
