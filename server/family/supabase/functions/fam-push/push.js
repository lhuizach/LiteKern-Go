// Go Family: sends the pop-up when the child's phone asks for more time (docs/FAMILY-PLAN.md).
// The database calls this with {"request": number}. The call proves nothing and needs to prove
// nothing: the database hands out the addresses for a real, fresh request once, and nothing else
// comes in from outside. Plain JavaScript with no libraries; push-test.mjs tries it with Node.

const SCOPE = "https://www.googleapis.com/auth/firebase.messaging";
const TOKEN_URL = "https://oauth2.googleapis.com/token";

const reply = (status, body) =>
    new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json" } });

const b64url = (bytes) => btoa(String.fromCharCode(...new Uint8Array(bytes)))
    .replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
const b64urlText = (text) => b64url(new TextEncoder().encode(text));
const unb64 = (text) => Uint8Array.from(atob(text), (c) => c.charCodeAt(0));

// Firebase's service account file, saved as the secret FCM_SERVICE_ACCOUNT_B64.
function account(env) {
    try {
        const a = JSON.parse(new TextDecoder().decode(unb64(env.FCM_SERVICE_ACCOUNT_B64 || "")));
        return a.client_email && a.private_key && a.project_id ? a : null;
    } catch (e) {
        return null;
    }
}

// The project's own server key, which Supabase gives every function (new name, then old).
function serverKey(env) {
    try {
        const k = JSON.parse(env.SUPABASE_SECRET_KEYS || "{}").default;
        if (k)
            return k;
    } catch (e) { /* the old one */ }
    return env.SUPABASE_SERVICE_ROLE_KEY || "";
}

async function database(env, net, name, args) {
    const key = serverKey(env);
    const headers = { apikey: key, "content-type": "application/json" };
    if (key.startsWith("eyJ"))                      // only the old kind is also a sign-in token
        headers.authorization = "Bearer " + key;
    const res = await net(env.SUPABASE_URL + "/rest/v1/rpc/" + name,
                          { method: "POST", headers, body: JSON.stringify(args) });
    if (!res.ok)
        throw new Error(name + ": the database said " + res.status);
    const text = await res.text();
    return text ? JSON.parse(text) : null;
}

async function accessToken(a, net) {
    const now = Math.floor(Date.now() / 1000);
    const signed = b64urlText(JSON.stringify({ alg: "RS256", typ: "JWT" })) + "." +
        b64urlText(JSON.stringify({ iss: a.client_email, scope: SCOPE, aud: TOKEN_URL, iat: now, exp: now + 600 }));
    const der = unb64(a.private_key.replace(/-----[^-]+-----/g, "").replace(/\s/g, ""));
    const key = await crypto.subtle.importKey("pkcs8", der, { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" },
                                              false, ["sign"]);
    const signature = await crypto.subtle.sign("RSASSA-PKCS1-v1_5", key, new TextEncoder().encode(signed));
    const res = await net(TOKEN_URL, {
        method: "POST",
        headers: { "content-type": "application/x-www-form-urlencoded" },
        body: new URLSearchParams({ grant_type: "urn:ietf:params:oauth:grant-type:jwt-bearer",
                                    assertion: signed + "." + b64url(signature) }).toString(),
    });
    if (!res.ok)
        throw new Error("Google refused the key: " + res.status);
    return (await res.json()).access_token;
}

export function words(reason, app) {
    return "Asking for " + (reason === 2 ? "more time at bedtime" : reason === 3 ? "more screen time"
        : reason === 5 && app ? "more time for " + app : reason === 6 ? "more time for games" : "more time");
}

export async function handle(req, env, net) {
    if (req.method !== "POST")
        return reply(405, { error: "post" });
    let id = 0;
    try {
        id = (await req.json()).request;
    } catch (e) { /* refused below */ }
    if (!Number.isSafeInteger(id) || id < 1)
        return reply(400, { error: "request" });
    const a = account(env);
    if (!a)
        return reply(503, { error: "no Firebase key" });    // checked first: the request isn't used up
    try {
        const got = await database(env, net, "fam_push_take", { p_request: id });
        if (!got || !got.tokens.length)
            return reply(200, { sent: 0 });
        const bearer = await accessToken(a, net);
        let sent = 0;
        for (const token of got.tokens) {
            const res = await net("https://fcm.googleapis.com/v1/projects/" + a.project_id + "/messages:send", {
                method: "POST",
                headers: { authorization: "Bearer " + bearer, "content-type": "application/json" },
                body: JSON.stringify({ message: {
                    token,
                    notification: { title: words(got.reason, got.app), body: "Open Go Family to answer." },
                    // a request is only open for two hours
                    android: { priority: "HIGH", ttl: "7200s",
                               notification: { channel_id: "asks", tag: "ask-" + id } },
                } }),
            });
            if (res.ok)
                sent++;
            else if (res.status === 404)                    // the app was removed from that phone
                await database(env, net, "fam_push_gone", { p_token: token });
            else
                console.error("Firebase said " + res.status);
        }
        return reply(200, { sent });
    } catch (e) {
        console.error(e.message);
        return reply(502, { error: "not sent" });
    }
}
