// LiteKern Go: save Firebase's service account file as the pop-up sender's secret on the family
// server (docs/FAMILY-PLAN.md, step 5). The owner runs this; the file is a secret and stays out of git.
//   node tools\set-push-key.mjs "C:\path\to\the-downloaded-file.json"
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { fileURLToPath } from "node:url";

const file = process.argv[2];
const stop = (why) => { console.error(why); process.exit(1); };
if (!file)
    stop("Give the downloaded key file.");

const conf = fileURLToPath(new URL("../server/family/family.conf", import.meta.url));
const url = /^url=(\S+)/m.exec(readFileSync(conf, "utf8"));
if (!url)
    stop("No server address in " + conf);
const project = new URL(url[1]).hostname.split(".")[0];

let text, key;
try {
    text = readFileSync(file, "utf8");
    key = JSON.parse(text.replace(/^\uFEFF/, ""));
} catch (e) {
    stop("Couldn't read that file.");                 // never the parser's words: they quote the file
}
if (key.type !== "service_account" || !key.private_key)
    stop("That isn't a service account key (Firebase: Project settings, Service accounts, Generate new private key).");

// Through a file, so the key is never on a command line; the file is removed straight after.
const dir = mkdtempSync(join(tmpdir(), "push-"));
const env = join(dir, "key.env");
let failed = false;
try {
    writeFileSync(env, "FCM_SERVICE_ACCOUNT_B64=" + Buffer.from(JSON.stringify(key)).toString("base64") + "\n");
    const args = ["supabase", "secrets", "set", "--env-file", env, "--project-ref", project];
    if (process.platform === "win32")
        execFileSync("cmd.exe", ["/c", "npx.cmd", ...args], { stdio: "inherit" });
    else
        execFileSync("npx", args, { stdio: "inherit" });
} catch (e) {
    failed = true;
} finally {
    rmSync(dir, { recursive: true, force: true });
}
if (failed)
    stop("The server did not take the key.");
console.log("Saved. Now delete the downloaded file, or keep it somewhere safe outside the project:\n  " + file);
