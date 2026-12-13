# Family controls plan

Parental controls for the brother's phone, for parents who know Google Family Link. Written 27 Nov 2026. **Phase 1 (Activity) is built and tested on the PC (2 Dec 2026); the owner says it all works on the phone (2 Dec 2026).** Phases 2 and 3 are built too (see their sections); phase 4, website rules, is planned (5 Dec 2026).

Working name: **Family**.

## What the parents get

| Control | Like in Family Link | Phase |
|---|---|---|
| Today's screen time, per app, and the last 7 days | Activity | 1 |
| A daily screen time limit, set per weekday | Daily limit | 2 |
| Bedtime (a locked period each night, per weekday) | Downtime | 2 |
| A daily limit for one app, or for a group (all games) | App limits | 2 |
| Block an app, or mark it always allowed | Block / unlimited | 2 |
| Lock now, and bonus time for today | Lock, bonus time | 2 |
| All of the above from the parents' own phones | Parent app | 3 |
| "Ask for more time", answered from their phone | Requests | 3 |
| Website rules: block list, or only an allowed list | Site filters | 4 |

Not planned:

- **Location.** The modem is never started, and we have no working location source.
- **Calls, texts and SIM controls.** The phone has none.
- **App install approval.** There's no app store: apps only arrive in a system update. A new app can start out blocked until a parent allows it.
- **Reading his messages, typing, pictures or browsing history.** Parents see how long each app was used, nothing inside it.

## What "our own OS" does and doesn't give us

- **Gives:** the shell starts every app, draws every window and knows which one is in front. Counting time and stopping apps needs no permissions from anyone, and he can't uninstall it.
- **Doesn't give:** control from far away for free. That needs a server in the middle, and the phone only hears from it **while it's on Wi-Fi** (there's no mobile data).
- **Can't stop:** someone with a PC, this project and the know-how can boot other software through lk2nd (Volume Down) or download mode and wipe or change the phone. From phase 3, the parents' page shows when the phone last checked in. The ssh key on the owner's PC is also a way past every control.

## How it works

**The shell enforces; the app only shows and edits.** A new `kernel/family.c` holds the rules, counts time and decides. `apps/family` is its screen. This way, closing or crashing the app changes nothing.

- **Counting:** once a second, with the screen on and unlocked, add to today's total and to the front app's. An app in the background (music playing) doesn't count.
- **Time runs out:** warnings at 15, 5 and 1 minutes. Then the shell closes the app the normal way, so it can save (LiteSuite already keeps unsaved work), and shows a "time's up" screen: why, when it ends, and a **Parent** button. Apps are closed, not frozen: freezing one that is playing sound makes the speaker loop.
- **Bedtime or the daily limit:** the same screen over the whole phone. Always usable: Clock (alarms still ring), the torch, power off, and whatever the parents mark always allowed. Everything else is closed, including music in the background.
- **Parent PIN:** separate from the phone's user accounts, 6 digits or more, kept hashed. **The shell checks it** before accepting any change, because any app can make a system call. Wrong tries slow down.
- **His side:** he can always open Family to see his time left, the rules, and what his parents can see.
- **Files:** rules and usage live in `/LiteKern/family/`. No app may read or write it, whatever the user's role (today's `settings_private` lets admins in, so this needs its own check). The USB "Phone" folder already hides `/LiteKern`.

## Ways around it to close

| Trick | Answer |
|---|---|
| Restart to reset the count | Save the count at least once a minute |
| Change the time zone to dodge bedtime | The time zone is locked while controls are on (Run Setup Again skips that page) |
| Let the clock go wrong while offline | Count use with the uptime clock; never give a new day when the date goes backwards. **Checked 2 Dec 2026: the phone does not keep the date when off**, see "The phone's clock" below; phase 2 needs an answer for bedtime |
| Switch user, add a user | The limits belong to the phone, not the user account |
| Airplane mode to avoid new rules | The last rules stay in force offline |
| Cover screen | Time keeps counting, and a lock still applies |
| Another way into a blocked app (open a file from Files, a widget's helper) | Check where the shell starts and opens apps, not just the home screen icon |
| NetSurf instead of Browser | Block it, or remove it, when website rules are on |

## The phone's clock (checked 2 Dec 2026, read-only over ssh)

The plan asked whether the phone keeps the time while off. Short answer: **it keeps a counter, not the date.**

- The only clock is the PMIC's RTC (`rtc-pm8xxx`, `rtc@6000`). At the last start (about 17:39 UTC on 2 Dec) it held **1970-01-31 20:34:47** (2,666,087 s): a counter that has run for about 30.9 days since it was last zeroed (about 1 Nov 2026), through restarts and probably power-offs, but never holding a date. The kernel sets the system clock from it at boot (`setting system clock to 1970-01-31T20:34:47`).
- **It can't be set.** After "net: clock set from the internet" (17:39) the RTC still read 1970-01-31 (`hwclock -r`, `/sys/class/rtc/rtc0/date`), so the shell's `hwclock -w` (platform/net.c) does nothing on this phone. The device tree node has no `allow-set-time` property; from the driver's source (not tried) that is what makes it refuse writes.
- So after **every** start, until the phone has been online long enough for ntpd (busybox, once, retried each minute: `platform/net.c`), the date is January 1970. In airplane mode or off Wi-Fi after a restart it stays that way.
- Phase 1 copes (it never counts under a pre-2026 date). **Phase 2 needs a plan for bedtime and the daily reset without a date.** Options: (a) save the last known date and the RTC's seconds with each usage save, and after a start take the date as saved date plus RTC seconds since (works if the counter really runs while the phone is off: the 31 days suggest it does, but it isn't proven: read `/sys/class/rtc/rtc0/since_epoch`, power off for a known time, read it again); (b) add `allow-set-time` to the device tree in `phone/kernel/` so the NTP time sticks (a kernel patch, needs a flash); (c) accept "bedtime only works after the first online time since a restart" and say so. Also an RTC that restarts from zero when the battery is pulled would make (a) wrong until the next NTP; the shell should only trust a saved offset that still adds up.
- Not checked: how it behaves with the battery out or flat (the zero point near 1 Nov hints that it resets then).
- Reading on 3 Dec: `since_epoch` 2759684 at 19:39:34 UTC (up 42725 s). Against 2666334 at 17:43:43 UTC on 2 Dec: the counter moved 93350 s in 93351 s of real time, with at least one restart in between. So it runs through restarts.
- Power-off test (3 Dec): the owner powered the phone off and on after the 19:39:34 reading; it booted about 20:35:39 UTC (RTC 2763058 at boot). Read at 21:01:00: 2764571, so 4887 s of counter in 4886 s of real time. **The counter runs while the phone is off** (how long it was off in that gap was not noted). Option (a) works with the battery in. Still not checked: battery out or flat.

## Remote control (phase 3)

**Asked for (3 Dec 2026):** the parents want an Android app (an APK) on their own phone that connects to his phone, to see the screen time and change the rules. The plan below said a web page; an APK can be that same page in an app shell (as R3lay is, with Capacitor). **Decided (owner, 3 Dec 2026): it works from anywhere**, so it goes through a server (Supabase in its own project, as offered with that choice; nothing is created yet). **Both parents are on Android (owner, 3 Dec 2026)**, so an APK covers both. The owner says their Supabase has 500 MB of storage (3 Dec), and asks to be told when to create the project: **at the start of phase 3, not before.**

- **Parents:** a web page they open on their own phones and add to the home screen. No app store needed, Android or iPhone.
- **Server:** Supabase, which R3lay already uses. Its own project, separate from R3lay's.
- **Phone:** checks every minute or so on Wi-Fi: takes new rules, sends usage totals and "ask for more time" requests.
- **Safety:** each parent has their own sign-in. The phone has its own key that can only read its rules and add usage and requests; the server's row rules must stop it changing rules or granting time. Tests must try exactly that.
- **When both change something:** the newest change wins, and the page says when the phone last picked up the rules. "Lock now" must show whether it has arrived.
- **To check before building:** the free plan's limits (for example pausing an unused project), and where the page is hosted. Creating the project and accounts is the owner's or parents' job.
- A server outage never unlocks or bricks the phone: it carries on with the last rules.

### Phase 3, started 4 Dec 2026

Decided (owner, 4 Dec 2026):

- **Linking:** each parent makes their own email and password sign-in in the app, then types a one-time code that his phone shows behind the parent PIN.
- **"Ask for more time":** a pop-up on the parents' phones. This needs a Google Firebase project for the push messages, as well as Supabase (the owner's or parents' to create, at step 5).

Checked 4 Dec 2026:

- The owner's Supabase organisation is on the Free plan with one project (R3lay's), so there is room for one more: the Free plan allows 2 active projects, 500 MB of database, and pauses a project after a week with too little activity (Supabase's pricing page and FAQ, found by search). The phone checking in should keep it awake; if it is off or away from Wi-Fi for a week, the project pauses and is restored by hand from the dashboard. Unverified: that the check-ins count as enough activity.
- The PC has no Android build tools (no Java, Android SDK or Gradle, on Windows or in WSL). Building the APK needs them downloaded, and Google's SDK terms accepted by the owner.
- The phone can talk https from C the way R3lay does (libcurl, in every image).

Steps:

1. **Server:** tables and row rules in the new project; tests that try to cheat with the phone's key.
   **Done 4 Dec 2026** in the owner's new project (its own organisation, region eu-west-1). `server/family/schema.sql` is applied; `server/family/test.sql` reported 0 failed (it undoes itself; the project had no users or devices after). Over the web with only the public key: the parents' overview, a wrong phone secret and a direct table read were refused. The security advisor warns only that the ten functions can be called with the public key or by any signed-in user: that is how they are meant to be used, each checks who is asking.
   - How it works: tables in a schema the API doesn't serve; the phone proves itself with a secret only it holds; parents sign in and see only a phone they linked with its 8-digit code (10 minutes, once; wrong guesses make a wait). The phone fetches parents' commands and reports back; the PIN never goes to the server.
   - The address and public key are in `server/family/family.conf` (not in git). The connector in Claude covers the R3lay organisation only, so this project is reached with the Supabase CLI (`npx.cmd supabase db query --remote=<ref> --file ...`, the owner logged in).
   - Not checked yet: whether new parents get the confirmation email on the free plan (before step 3).
2. **Phone:** linking screen behind the parent PIN, and a sync helper (rules down; usage, requests and last check-in up). The shell still decides and enforces.
   **Built and tested on the PC 4 Dec 2026, against a made-up server only; written to the phone's system the same day (owner's yes; the one before is `~/lkx-phone/backup/initramfs-2026-12-04-before-family-phase3`). After a restart the owner got a linking code (4 Dec), so the phone reaches the real server.** See "Phase 3 on the phone's side" below.
3. **Parents' page:** sign in, link, see, change, lock now, bonus time. Tried on the PC in a browser first.
   **Built and tried 4 Dec 2026** in a browser on the PC, against the made-up server with the PC shell as the phone. **The owner then used it against the real server and their phone (4 Dec): it all worked, lock now included. The owner says it looks horrible and counts it as a beta: it needs a proper redesign before it goes into the app.** **Redesigned the same day** (tried on the PC only; the owner accepted the new look). See "The parents' page" below.
4. **APK:** that page wrapped for Android.
5. **Pop-ups:** Firebase, and a server function that sends the message when a request arrives.

### Phase 3 on the phone's side (4 Dec 2026)

- **Linking:** Family > Parent controls (PIN) > Parents' phones > Show a linking code: 8 digits, 10 minutes, once. The same page lists the linked parents' sign-in emails and has "Unlink all parents' phones". The code and the emails are only handed to the app with the PIN.
- **Check-ins:** only once a code has been asked for or a parent is linked. Every 5 s while a code shows; 10 s while a request waits with the screen on; otherwise 60 s with the screen on and 300 s with it off; at once when the screen comes on. Up go the rules' state, today's and the week's screen time and each app's time; down come the parents' changes and answers. A change is carried out once, even if it is sent again.
- **Who does what:** `platform/famlink.c` (the shell) keeps the link and applies changes through `kernel/famrules.c`; each call to the server is made by a short-lived helper, `lkx-famnet` (`platform/tools/famnet.c`), which gives up root first. The link (the phone's own secret) is in `/LiteKern/family/link.a`/`link.b`, closed to apps. The parent PIN never leaves the phone.
- **Ask for time:** on a linked phone the "time's up" screen has "Ask for time" beside Parent (screen time, bedtime, an app's or the games' limit; not lock now or a blocked app). The phone waits 2 hours for an answer. Until steps 3 to 5 exist, nobody can answer.
- **Server settings:** `linux/build.sh` copies `server/family/family.conf` (not in git) into the system. A system built without it says no family server is set up.
- **Tests:** the "family link:" checks in `tests/linux/test-linux.sh`, with `tests/linux/family-server.py` standing in for the server. The full suite passed (122) before a last small fix (one check-in after a code runs out or a restart, so a late use of the code is seen); the family link checks, with one more for that, passed after it.

Limits and unverified:

- Parents can only reach the phone while it is on and has Wi-Fi. With Wi-Fi off or airplane mode on (the brother can do both) changes and requests wait; the phone carries on with the rules it has.
- Anyone who knows the parent PIN can link a phone of their own.
- Seen on the phone against the real server: getting a linking code (4 Dec). Never tried: a parent linking, changes coming down, "Ask for time", check-ins with the screen off, the cost in battery.

### The parents' page (4 Dec 2026)

- **Files:** `server/family/app/` (plain HTML, CSS and JavaScript, no libraries). `config.js` holds the server's address and public key and is not in git; `bash tools/family-page.sh` (WSL) makes it from `server/family/family.conf` and serves the page at http://127.0.0.1:8088/. For the Android app the same files are to be bundled into it, so nothing needs hosting.
- **What it does:** sign in or create a sign-in; link with the phone's code; Today (screen time, whether it's locked and why, last check-in, requests with +15/+30/+60/No, lock and unlock, extra time, changes still waiting or refused, 7 days, time per app); Rules (screen time and bedtime for every day or one day, games); Apps (allowed, always open, blocked, minutes a day); More (controls off and on, reset the controls, linked parents, link another phone, stop following, sign out). It looks again every 8 s while open.
- **Tried on the PC:** sign in, link, lock now, blocking an app, bedtime, a request from the phone answered with 30 minutes and the phone opening. The new-account "check your email" message too. Not tried: stop following, reset, controls off/on, a single day's rules, two phones.
- **Redesign (4 Dec 2026):** after the owner's verdict on the first look. A floating tab bar, rounded cards, choices in bottom sheets, a ring for today's time, a confirm step before switching the controls off, resetting them or stopping following, light and dark. Line icons of our own (`icons.js`). Headings use Ubuntu Sans, bundled in `fonts/` with its licence (UFL 1.0), so the page loads nothing from outside. The server calls are as before. No change on the phone.
  - Tried on the PC against the made-up server (browser at phone size): sign in, link, Today, lock now, extra time, a request answered with 30 minutes, Rules and its limit and bedtime sheets, Apps and an app's sheet, More, switching the controls off; Today and the request card also in light, the request card also 320 wide. The 7 "family link:" checks passed after it.
  - Not tried: reset, stop following, creating a sign-in, a single day's rules, two phones, the other pages in light, a real Android phone, and the new look against the real server.
- **Test server:** `tests/linux/family-server.py --linked --page server/family/app --port N` plays the parents' side too.

**New parents' sign-ins on the real server** (settled 4 Dec: the owner turned "Confirm email" off; still to do: turn "Allow new users to sign up" off once both parents have sign-ins). Why: the project asked for the email address to be confirmed, and Supabase's built-in mailer only sends to the addresses of the project's own team (Supabase docs, "Custom SMTP"; read 4 Dec 2026). So a parent creating a sign-in would get no email. Choices: turn "Confirm email" off in the project (a linking code is still needed to see anything; but anyone with the public key could then make accounts, and password reset emails still wouldn't arrive), or set up an own mail sender (custom SMTP, needs an account with a mail service), or the owner makes the two sign-ins in the dashboard, marked confirmed.

### The Android app: plan (4 Dec 2026)

Nothing here is built. The owner accepted the new look and asked for the plan (4 Dec).

**What it is:** a small app of our own ("Go Family"), Java, one screen holding a WebView that shows the page's files from inside the APK. Nothing is hosted. No Capacitor or other framework: the page needs nothing from one, and pop-ups need only Firebase's own library.

- The files are served to the WebView from a made-up https address inside the app, so the page's `default-src 'self'` rule and its saved sign-in work as in a browser. Only that address can be opened; everything else is refused. The only traffic out is to the family server.
- The build copies `server/family/app/` and makes `config.js` from `server/family/family.conf`, as `tools/family-page.sh` does.
- Android things to add: the Back button closes a sheet, then goes to Today, then leaves; the page kept clear of the status and navigation bars; an icon; the phone's light or dark setting followed.
- Permissions: internet only (notifications at step 5). App backup off, so the saved sign-in isn't copied to a Google backup. Plain http refused (a test build may allow the PC's test server).
- Oldest Android: 8 (proposed). The parents' phones and their Android versions aren't known yet.

**Build tools** (none on this PC: no Java, Android SDK, Gradle or adb; 275 GB free). Native Windows, outside the repo:

| What | From | Size |
|---|---|---|
| JDK 17 | Microsoft or Eclipse Temurin, through `winget` | not checked (about 200 MB, a guess) |
| `commandlinetools-win_latest.zip` | developer.android.com/studio | not stated on the page |
| SDK platform, build tools 36, platform tools | Google, through those tools | not checked |
| Gradle 9.6.0 and the Android Gradle plugin 9.5.3 | gradle.org, Google's Maven | not checked |

Versions are from developer.android.com/build/releases/gradle-plugin (read 4 Dec). Google's pages call the old `sdkmanager` deprecated in favour of the "Android CLI": use whichever the download gives. The Android SDK licence is the owner's to accept. Android Studio (1.5 GB) isn't needed.

**Signing key:** made once on this PC, kept out of git (the repo is public) and backed up with the other things under "Not in git". Without it an update can't be installed over the app: it would have to be removed and signed in again.

**Google's developer verification** (developer.android.com/developer-verification and its FAQ, read 4 Dec): it started 30 Sept 2026 for four other countries and goes "globally" in 2027; the pages give no UK date (news sites say from January 2027, not confirmed on Google's pages). An app from an unregistered developer then installs only through adb, or through the "advanced flow": developer mode, a restart, a one-day wait, once. The other way is a free "limited distribution account": no government ID, needs a Google account with 2-step verification and a payments profile, up to 50 devices that each accept by QR code or link. Minimum age not stated. Not needed to build or try the app; decide before it matters.

**Steps** (each one thing, tried before the next):

1. Install the build tools.
   **Done 4 Dec (owner's yes):** in `C:\Users\User\android-tools\` (no installer, no admin; `dl\` keeps the zips): Microsoft OpenJDK 17.0.21.1 (`jdk\jdk-17.0.21.1+2`, 179 MB, checksum matched, `java.exe` signed by Microsoft) and Gradle 9.6.0 (`gradle\gradle-9.6.0`, 134 MB, checksum matched, no detections on VirusTotal). Both run; Windows Defender found no threats in `dl\`.
   After the owner accepted the Android SDK licence (4 Dec): `commandlinetools-win_latest.zip` (revision 24.0, 141.5 MB, sha256 `38b020bc7228564ced7ca5657410569f2528e1a64d4987d9a3eb5ca19c2fdf4a`; Google's page gives no checksum; no detections on VirusTotal; `android.exe` signed by Google) in `sdk\cmdline-tools\latest`, then with its `android sdk install` (it replaces `sdkmanager`): `platform-tools` 37.0.3, `platforms/android-36`, `build-tools/36.0.0`. No further prompt came; only `android-sdk-license` is in `sdk\licenses`. `adb` and `aapt2` run. About 1.3 GB in all. Nothing is on the system PATH: builds set `JAVA_HOME` and `ANDROID_HOME` (`C:\Users\User\android-tools\sdk`) themselves. The Android Gradle plugin downloads at the first build.
2. The app shows the page, tried against the made-up server. Needs somewhere to run it: one of the parents' phones (or another Android phone) on USB, or Google's emulator (another large download).
   **Done 4 Dec: it runs on an Android phone the owner plugged in over USB (a Galaxy S10e, Android 12), against the made-up server with the PC shell as the child's phone.** Seen there: sign in, Today, Rules and the screen time sheet, Apps, More, Back (closes the sheet, goes to Today, then leaves the app), the sign-in kept across a reinstall, "Lock the phone now" carried out by the PC shell and shown as locked, the page clear of the system bars and the keyboard, dark look. Fixed on the way: after signing in the page opened scrolled partway down. A window of Android's own came up for a moment after each sign-in and went by itself (not identified; perhaps the offer to save the password). Not tried: the light look, Android 15 or later (where the app does the edges itself), linking by code, the other buttons, the real server.
   `server/family/android/` (one Java activity, which also has step 3's Back handling, edges, icon and light/dark), built by `bash tools/build-family-app.sh test` (Git Bash on Windows) into `app/build/outputs/apk/debug/app-debug.apk` (1.4 MB, internet permission only). The test build is `app.litekern.family.test`, "Go Family test", may talk plain http to 127.0.0.1 only, and its page reaches the PC's test server through `adb reverse tcp:8799 tcp:8799`. Without `test` it points at the real server. No release build or signing key yet.
3. Back button, edges, icon; then against the real server.
4. Signing key, a release build, installed on both parents' phones. Then turn "Allow new users to sign up" off.
   **Ready for the owner (5 Dec):** the owner sends the APK file to the parents themselves. `bash tools/build-family-app.sh release` makes the unsigned app (real server, not debuggable, no plain http, internet permission only, version 1.0); `tools\sign-family-app.cmd` signs it into `server/family/android/GoFamily.apk` (not in git). Its first run makes the key at `C:\Users\User\android-tools\keys\go-family.keystore` with a password only the owner types: **both must be copied to a safe place**; without them an update can't be installed over the app. For a new version, raise `versionCode` in `app/build.gradle`, build, sign. The signing script was tried with a throwaway key (deleted after); the real server answers the app's address (checked from the PC, 5 Dec). Not yet tried: the release app on any phone, or the app against the real server.
   The owner signed 1.0 (5 Dec). **1.1 (5 Dec, owner's wish):** Today shows the apps used today right under the screen time (a smaller ring beside the state; the top four, "Show all" for the rest; apps under a minute are left out). Only today's: the phone sends no per-app times for earlier days. Tried in a PC browser against the made-up server with made-up times, dark and light; built, waiting for the owner's signature.
   **The first key's password was forgotten (5 Dec).** The old key was set aside (`keys\go-family-forgotten.keystore`); the next run of `tools\sign-family-app.cmd` makes a new one. It now saves the password the owner chooses beside the key (`go-family.keystore.pass`, encrypted to the owner's Windows account), so later versions sign without asking, also when Claude runs it; anything running under that account could do the same. The saved copy is useless on another PC: the owner still needs the password written down. A phone that has the 1.0 app (old key) must uninstall it before installing a new-key version, then sign in again (the link is on the server). Tried with throwaway keys and stand-in input.
   **The release app reaches the real server (owner, 5 Dec).** The owner first said Today showed the apps, then that they weren't showing. Found the same day (server and phone log read, nothing changed): the phone counted right, but Clock and Family take no rules and so weren't in the list it sends; they were 337 of the day's 402 seconds (the rest, apart from 11 s in two apps, home screen). **Fix:** the phone now sends their time too, marked `fixed`; version 1.1 shows them on Today with no new APK (its Apps page would also list them as "Always open", and the phone refuses a rule for them; 1.2 leaves them out). Apps under a minute are still left out. Checked on the PC (the "family link:" checks, 8 of 8); **written to the phone's system 5 Dec (owner's yes; the one before is `~/lkx-phone/backup/initramfs-2026-12-05-before-family-clock-time`). Seen after a restart: it shows on Today (owner, 5 Dec).** Still to do: new sign-ups off once both have sign-ins, a safe copy of the key and password.
5. Pop-ups: the owner creates a Firebase project; its `google-services.json` and the server's sending key stay out of git; the app gives the server each parent's push address; a server function sends a message when the phone asks for time. See "Pop-ups (step 5)" below.

### Pop-ups (step 5, 5 Dec 2026)

**Works: a real pop-up arrived (5 Dec).** The owner said to start, made the Firebase project, saved the sending key and said go ahead (5 Dec).

- **Done 5 Dec:** `push.sql` run on "Go Family" (it adds `pg_net`); `push-test.sql` there: 13 of 13 pass after one fix (`seen_at` now defaults to `clock_timestamp()`; with `now()` the five newest addresses weren't well ordered inside one transaction); `fam-push` deployed without the sign-in check (`npx.cmd supabase functions deploy fam-push --no-verify-jwt --use-api --yes --remote=<ref> --workdir serveramily`) and `push_url` saved; a made-up request number answers "sent 0", a malformed one is refused. App 1.2 test build against the real server (`bash tools/build-family-app.sh`) builds with Firebase's library (4.1 MB; adds notification, network state, wake lock and Google messaging permissions).

- **How:** the phone asks for time as before (no change on the phone). The database (`server/family/push.sql`, run after `schema.sql`) calls the function `fam-push` (`server/family/supabase/functions/fam-push/`), which sends "Asking for more screen time" (or the app's name, games, bedtime) through Firebase to each linked parent's phone. A tap opens the app; the answer is given there as before. No buttons on the pop-up itself.
- **The function takes calls from anyone.** All it accepts is a request's number: the database hands out addresses once, for a real unanswered request under 10 minutes old. So no extra shared password is needed.
- **What Firebase sees:** the words of the pop-up (an app's name can be in it) and the phones' push addresses. No sign-in, no screen time. The app contacts Firebase only once a parent is signed in and linked; analytics are switched off. Signing out throws the address away.
- **Price:** Cloud Messaging is "No-cost" on the Spark plan, no payment method (firebase.google.com/pricing, read 5 Dec). Supabase's free limits for functions: not checked.
- **App 1.2:** notification permission (Android 13 and later asks the parent), a "Pop-ups" row under More. New library: `com.google.firebase:firebase-messaging` 26.0.2 and what it depends on, from Google's Maven; it adds its own permissions to "internet only". Built without `google-services.json` it has pop-ups off.
- **Tried on the PC:** the sender against a made-up database and Google (`node server/family/push-test.mjs`, all 14 pass); the page's part in a PC browser with a stand-in for the app (address sent after sign-in, More shows it, removed at sign-out); the key script with a fake key and a fake `npx`.
- **Limits:** a phone that is signed out with no network may keep its old address until Firebase reports it gone. If Firebase changes an app's address, pop-ups stop until the app is next opened.

**The owner's part:**
1. console.firebase.google.com: create a project (any name; Google Analytics off; the free Spark plan).
2. Add an Android app with the package name `app.litekern.family`, and a second one `app.litekern.family.test`. Then download `google-services.json` (it lists both) and put it at `server/family/android/app/google-services.json`.
3. Project settings, Service accounts, Generate new private key. This file is a secret. Run `node tools\set-push-key.mjs "path to that file"`, then delete the download.

**Real try (owner, 5 Dec):** the 1.2 test build on the Galaxy S10e, signed in and linked; after "Ask for time" on the brother's phone the pop-up appeared. Not reported: answering from it, the permission prompt, a parent's own phone, the app closed for a long while. Note for testing: **Lock now has no "Ask for time" button**; only a used-up time limit or bedtime does. 1.2 for the parents was then built and signed (`GoFamily.apk`).

**App icons (1.3, 5 Dec, owner's wish):** the parents' app shows the phone's own app icons (`assets/icons`, copied into the app by `tools/build-family-app.sh` and beside the page by `tools/family-page.sh`; the untracked `server/family/app/appicons/`) in place of the line drawings. A new phone app needs a line in `APP_ICONS` (`server/family/app/icons.js`), or it gets a plain tile. Tried in a PC browser against the made-up server (all load; an unknown app gets the plain tile). 1.3 built and signed; not yet seen on a phone.

## Phases

Each ends with PC tests passing, then a push to the phone with the owner's yes. PC tests need a way to speed up or set the clock.

1. **Activity.** Count time per app and show today and 7 days. Blocks nothing, so the counting can be proven right first.
   **Phase 1 status (2 Dec 2026): built, tested on the PC (90 tests pass), written to the phone with the owner's yes, and the owner says it all works after a restart (2 Dec 2026; backup `~/lkx-phone/backup/initramfs-2026-12-02-before-family-phase1`).**
   - `kernel/family.c` (the shell) counts once a second while the screen is on, the phone is unlocked and the first-run setup isn't showing: one second to today's total and to the front app (no front app, as on the home screen: the total only; an app in the background is never counted). It counts with the uptime clock, so a wrong clock can't change the amount. It keeps the last 7 days.
   - The date only says which day a second belongs to. It never goes back: a date earlier than the newest saved day stays on that day. A date before 2026-01-01 is no date (see "The phone's clock" below): the count stays on the newest saved day, or, with none, on a provisional day that the real date then takes over. The time zone setting is already in the date the shell reads, so a zone change moves the day at the next second (a phase 2 job: it needs the parent PIN).
   - Saved in `/LiteKern/family/usage.a` and `usage.b` (written in turn, each with a number and an end line, so a cut-off write leaves the other whole): at least once a minute while there is something new, when use stops (lock or screen off), and at midnight. A restart loses at most a minute.
   - No app can reach the folder: `settings_private` says yes for `/LiteKern/family` for everyone (also an admin, also a one-user phone), and the `LiteKern` folder itself can't be deleted or renamed by an app (`settings_locked`). The USB "Phone" folder already hid `/LiteKern`, and LiteConnekt's own check refuses it. Not covered: the owner's ssh key and a PC with the disk.
   - Apps get numbers only through `SYS_FAMILY` (54, `k86_family`): today, 7 daily totals, today per app. The Family app (`apps/family`, own bar, Settings' kit) shows today's total, a 7-day bar chart and per-app time, refreshed every 2 s. The brother can always open it.
   - Test hooks (PC only): `LKX_FAMILY_SPEED=N` (counting clock N times faster), `LKX_FAMILY_WALL="T=YYYY-MM-DD HH:MM:SS;T=..."` (a scripted date, which may go backwards; `platform/familyhost.c`). Tests: the "family:" block in `tests/linux/test-linux.sh` with `tests/linux/family-check.py`, and `tests/apps/familyspy`.
   - **Unverified on the phone:** everything: that the count follows real use, the save cost on the FAT data disk each minute, the app's look on the real screen, the first start with no earlier count. Limits: the day is the phone's local date; per-app time is by app name; 32 apps and 7 days are kept; screen-on time under a game steered by tilt counts like any other.
2. **Limits on the phone.** Parent PIN, daily limit, bedtime, app limits, block, lock now, bonus time, the time's-up screen, and the table of tricks above. Parents use it by typing their PIN on his phone.
   **Phase 2 status (3 Dec 2026): built and tested on the PC, then written to the phone's system on 3 Dec 2026 (owner's yes; the one before is `~/lkx-phone/backup/initramfs-2026-12-03-before-family-phase2`), and the owner says it all works (3 Dec 2026). Next: phase 3.** How it works and what it doesn't do: "Phase 2 as built" below.
3. **From the parents' phones.** The server, the web page, sync, requests.
4. **Website rules.** `lkx-webd` already blocks ad hosts, so it's the place for this. Covers the Browser only; R3lay and other online apps are controlled by blocking or limiting them.

## Phase 2 as built (3 Dec 2026)

- **Where:** `kernel/famrules.c` decides (rules, PIN, warnings), `kernel/desktop.c` carries it out (closes apps, the "time's up" screen), `kernel/family.c` counts and works out the date. `apps/family` shows and edits through `SYS_FAMILY_CTL` (55), which takes the PIN with every change.
- **Setting up:** Family > Parent controls > a PIN of 6 to 12 digits, twice. That switches the controls on. **Until a PIN is set, whoever holds the phone can set one**, so a parent should do it first.
- **PIN:** kept as a salted SHA-256 (20000 rounds) in `/LiteKern/family/rules.a`/`rules.b`. After 3 wrong ones there is a wait of 30 s, doubling to 15 minutes, kept through restarts. The Family app forgets the PIN on leaving the parents' pages, when it isn't in front, when the phone locks and after 2 minutes alone.
- **Whole-phone locks:** lock now, bedtime, daily limit. Usable then: Clock, Family, apps marked "Always open". Everything else is closed (music too) and the "time's up" screen stands where the home screen was, with those apps and a Parent button. Power and volume work.
- **One app:** Blocked, or its own daily limit, or the games together (Brickfit, Snake, Stackfall, Melon Knife, Traffic Racer, Blocksmith: a list in `famrules.c`). It is closed or refused, with the reason and OK.
- **Warnings:** a pop-up and a notification at 15, 5 and 1 minutes.
- **2 more minutes** (asked 3 Dec 2026, for when he's in the middle of something): a button on the "time's up" screen, no PIN. Once a day for each limit: the screen time, the games together, and each app that has its own limit. Not for bedtime, lock now or a blocked app (decided 3 Dec). While it can still be had, the app that was in front isn't closed at once: it is put aside for a minute and comes back as it was if the button is pressed; OK, Home, Back or the minute running out closes it. Taken ones are kept in the rules file, so a restart doesn't give them again. So the most it adds in a day is 2 minutes for each limit that is set.
- **Daily limit** is the whole day's screen time (any app, the home screen too). Time spent looking at the "time's up" screen isn't counted.
- **Bonus time** (15, 30, 60 minutes) lifts the daily limit and bedtime and ends "lock now". It is used up only while it is what keeps the phone open, and ends with the day or with the bedtime it was given in. It doesn't lift one app's limit or a block.
- **Locked while the controls are on:** the time zone (Settings is refused, and a change made some other way is put back). Turning the controls off (rules and PIN are kept) opens it. Run Setup Again is allowed (owner, 13 Dec 2026); while the controls are on it skips its time zone page.
- **The date after a restart:** saved with the counts as "date minus the clock's counter". With no date, it is worked out from the counter. A counter lower than the saved one isn't trusted.

Limits, known:

- **No torch:** the flashlight tile does nothing on our system yet, so "Clock, the torch and power off" is Clock and power off (and Family).
- **Battery out or flat:** if the counter starts again, there is no date until the phone has been online. Bedtime can't apply until then; the count stays on the newest saved day, so a used-up daily limit stays used up (a parent can give bonus time).
- A clock change for summer time while offline puts the worked-out time an hour off until the phone is online.
- New apps from a system update start out allowed.
- Not covered, as before: a PC with this project, lk2nd, or the owner's ssh key.

## Phase 4: website rules (plan, 5 Dec 2026)

**Status (5 Dec 2026): the phone's side without the engine is built and tested on the PC; nothing is on the phone.** See "Built so far" below.

### Built so far

- **Rules** (`kernel/famrules.c`): the mode, the adult-site switch and the two lists, in the rules file (`web MODE DNS`, `site LIST NAME`). A typed address is cut down to its name (`https://www.Example.com/x` is `example.com`); bare number addresses are refused. New calls: `K86_FAMCTL_WEB_MODE`, `_WEB_DNS`, `_WEB_SITE` (12 to 14), all behind the PIN.
- **For the engine:** `/dev/shm/lkx-web-rules`: `lkx-web-rules 1`, `mode off|block|only`, `safe 0|1`, then `block NAME` or `allow NAME` lines (under *only*, `allow classcharts.com` first), `end`. Written when it differs.
- **Browser and Class Charts stay closed** while website rules are on and the engine's marker (`/extras/alpine/usr/local/share/lkx-webd.filter`) is missing. No engine writes it yet, so **on a phone with only this, turning website rules on closes both apps.**
- **Adult sites:** done in the shell, not with a udhcpc script: each second `platform/familyhost.c` puts the family resolvers into `/etc/resolv.conf` (and the sandbox's copy), keeps the network's own beside it, and puts that back when switched off. On the PC it only touches the file `LKX_RESOLV` names. An engine already running may keep the old resolver until it next starts (not tried).
- **Family app:** Parent controls > Websites (mode, the list, add and remove, the adult switch); Rules shows them to the brother.
- **Tests:** the "family web:" checks and three more refusals in the spy check. Test hooks `LKX_WEB_RULES`, `LKX_WEB_ENGINE`, `LKX_RESOLV`; `tests/linux/family-rules.py` takes `web=` and `site=`.
- **Not built:** the engine's filtering, safe search and blocked page (steps 1, 3), the server and parents' app (5; the phone also refuses these changes from the server until then), "Ask for this site" (6).
- **Unverified on the phone:** all of it, the DNS switch especially.

### What parents get

- **Websites**, one of three: *No limits* (as now), *Block these sites*, or *Only these sites*.
- **Block adult sites**, a switch of its own, using a family DNS service (below).
- **Safe search**, forced while website rules are on.
- A "This site is blocked" page on the phone, with the site's name.
- The same from Family on the phone (behind the PIN) and from the parents' app.
- A site entry is a name such as `example.com` and covers its subdomains. Plain ASCII, up to 63 characters, up to 40 entries a list (the two lists are kept apart; 100 was planned, cut to what the app's pages and the rules file take comfortably).

### How it works

- **The shell decides, the engine carries it out.** `kernel/famrules.c` keeps the mode and lists in the rules file and writes a plain copy to `/dev/shm/lkx-web-rules` (the sandbox sees `/dev/shm`). It writes it at start (also when the answer is "no limits") and on every change.
- **`lkx-webd`** reads that file at start and when it changes. Browser and Class Charts share the engine, so both follow it. A page already open that is now blocked is replaced.
- **Block list:** requests to a listed site are refused. **Only these sites:** pages from anywhere else are refused; the pictures and scripts an allowed page fetches from other hosts still load, or most sites would break.
- **How the engine refuses** is for the trial (step 1): WebKit's content filter (already used for ads), its navigation decisions, or both. The trial must show what happens with redirects, frames (sign-in boxes are often frames from another site), pages kept by a site's own offline cache, and how long a 40-entry list takes to prepare on the phone.
- **Class Charts:** its own site stays allowed in every mode. To close it, parents block the app. Links that leave it follow the same website rules. Whether its sign-in needs other hosts is not known: try it.
- **Adult sites:** the phone's DNS servers are set to Cloudflare's family resolver (1.1.1.3 and 1.0.0.3: malware and adult content, per Cloudflare's [launch post](https://blog.cloudflare.com/introducing-1-1-1-1-for-families/), found by search 5 Dec). No list for us to keep, and it covers every app. udhcpc writes the network's own DNS into `/etc/resolv.conf` with each lease, so the shell puts the family one back (see "Built so far"). Unverified: that it works on the home and school networks (some block other DNS servers), and how good the filtering is.
- **Safe search:** DuckDuckGo (the Browser's home page) takes `kp=1` for strict ([its settings help](https://duckduckgo.com/duckduckgo-help-pages/settings/params)); not tried on the `html.` address we use. Other search engines: not covered unless the DNS service does it (unverified). Under *Only these sites* it doesn't matter.
- **Never unfiltered by accident:** the engine in `--serve` mode with no rules file refuses every page and says so. The engine is built separately from the system, so it leaves a marker saying it can filter; with website rules on and no marker, the shell keeps Browser and Class Charts closed with the reason. **Write the system first, then build the engine** (the other way round, the new engine under the old system blocks everything).
- **Old rules files:** the current parser skips lines it doesn't know, so adding site lines is safe. Going back to an older system keeps the other rules, but its next save drops the lists. `FILE_MAX` in `famrules.c` went up to 16 KB for two full lists.
- **Server:** new command numbers for the mode, the DNS switch and adding or removing a site. `fam_parent_command` takes only the listed numbers and a name of up to 31 characters, so it needs a migration on "Go Family" (owner's yes), plus tests in `test.sql`. The lists go up with the phone's state (limit 32 KB: two full lists are about 5 KB).
- **Privacy:** no browsing history is kept or sent, blocked tries included. The DNS service, if switched on, does see every name the phone looks up.

### Ways around it

| Trick | Answer |
|---|---|
| Another app's web view | Class Charts uses the same engine. NetSurf isn't in the phone's image (`buildroot-phone.defconfig`), so the row in the table above doesn't apply to the phone |
| Translation, cache or proxy sites | Only *Only these sites* really closes this. Say so on the parents' screen |
| Typing an address as numbers | Refuse bare IP addresses while website rules are on |
| Switching Wi-Fi network | The DNS setting is re-applied on every join |
| A website attacking the engine | WebKit's own sandbox is off (`engine_spawn`), so this is not a defence against that |
| Not covered | R3lay, Music's online tab, Weather: they don't show web pages. Block or limit the app. A PC with this project, as before |

### Steps

Each ends with tests passing. Anything that touches the phone or the server needs the owner's yes.

1. **Engine trial.** The new PC has no copy of the browser engine (`pc-enter.sh` needs one), so either make a PC sandbox (a download from Alpine's mirror) or try on the phone.
2. **Rules in the shell and the Family app**, with a pretend engine in the PC tests.
3. **Engine filtering and the blocked page.** Test redirects and frames against a test server.
4. **DNS switch and safe search.**
5. **Server and parents' app** (1.5): the Websites screen.
6. **"Ask for this site"** from the blocked page, as the time requests work (a new request reason; the site's name goes to the parents).

Steps 1 to 4 work on their own with the parent PIN on his phone.

## Decided (owner, 3 Dec 2026)

1. **Bedtime and the used-up daily limit:** only Clock, the torch and power off stay usable by default. Parents can mark more apps "always allowed".
2. **The brother knows:** he can open Family and see his time left, the rules and what his parents can see.
3. **Parents' own phones:** not from the start. Phase 2 (parent PIN on his phone) comes first; remote control is phase 3, later.
4. **The date after a restart:** save the last known date with the clock's counter and work the date out from the two (option (a) in "The phone's clock"). No flashing. First prove the counter runs while the phone is off.

## To decide

Nothing open. Phase 4's three questions were answered on 5 Dec 2026 (owner): both modes, *Block these sites* and *Only these sites*; yes to adult-site filtering through Cloudflare's family DNS, as a parent switch; yes to "Ask for this site".

## If something goes wrong

- Forgotten parent PIN: a reset from the parents' app (phase 3), or the owner over ssh: `touch /run/lkx-family-reset` on the phone wipes the PIN and every rule within a second (the screen time counts stay).
- A bug that locks the phone for good: the lock screen always allows power off, and the owner can turn controls off over ssh. Because the system is in RAM, ssh must keep working while locked.
