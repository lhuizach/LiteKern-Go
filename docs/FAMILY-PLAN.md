# Family controls plan

Parental controls for the brother's phone, for parents who know Google Family Link. Written 27 Nov 2026. Nothing here is built.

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
| Change the time zone to dodge bedtime | Time zone needs the parent PIN while controls are on |
| Let the clock go wrong while offline | Count use with the uptime clock; never give a new day when the date goes backwards. **Check first** whether the phone keeps the time when off |
| Switch user, add a user, run setup again | The limits belong to the phone, not the user account |
| Airplane mode to avoid new rules | The last rules stay in force offline |
| Cover screen | Time keeps counting, and a lock still applies |
| Another way into a blocked app (open a file from Files, a widget's helper) | Check where the shell starts and opens apps, not just the home screen icon |
| NetSurf instead of Browser | Block it, or remove it, when website rules are on |

## Remote control (phase 3)

- **Parents:** a web page they open on their own phones and add to the home screen. No app store needed, Android or iPhone.
- **Server:** Supabase, which R3lay already uses. Its own project, separate from R3lay's.
- **Phone:** checks every minute or so on Wi-Fi: takes new rules, sends usage totals and "ask for more time" requests.
- **Safety:** each parent has their own sign-in. The phone has its own key that can only read its rules and add usage and requests; the server's row rules must stop it changing rules or granting time. Tests must try exactly that.
- **When both change something:** the newest change wins, and the page says when the phone last picked up the rules. "Lock now" must show whether it has arrived.
- **To check before building:** the free plan's limits (for example pausing an unused project), and where the page is hosted. Creating the project and accounts is the owner's or parents' job.
- A server outage never unlocks or bricks the phone: it carries on with the last rules.

## Phases

Each ends with PC tests passing, then a push to the phone with the owner's yes. PC tests need a way to speed up or set the clock.

1. **Activity.** Count time per app and show today and 7 days. Blocks nothing, so the counting can be proven right first.
2. **Limits on the phone.** Parent PIN, daily limit, bedtime, app limits, block, lock now, bonus time, the time's-up screen, and the table of tricks above. Parents use it by typing their PIN on his phone.
3. **From the parents' phones.** The server, the web page, sync, requests.
4. **Website rules.** `lkx-webd` already blocks ad hosts, so it's the place for this. Covers the Browser only; R3lay and other online apps are controlled by blocking or limiting them.

## To decide

1. **Do the parents need control from their own phones from the start?** Family Link users usually expect it. The order above builds the on-phone part first because remote control sits on top of it.
2. **Is it fine to use Supabase (a new project)?**
3. **What stays usable during bedtime** besides Clock and the torch? Music? R3lay?
4. **Does the brother know?** The plan assumes yes: he can see the rules and what's shared.

## If something goes wrong

- Forgotten parent PIN: a reset from the parents' page (phase 3), or the owner over ssh.
- A bug that locks the phone for good: the lock screen always allows power off, and the owner can turn controls off over ssh. Because the system is in RAM, ssh must keep working while locked.
