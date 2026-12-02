# LiteConnekt on LiteKern Go

LiteConnekt links this phone with a LiteKern X computer on the same Wi-Fi:
pair them once with a 6-digit code, see what's connected, and send files
either way. The plan, the design and the security rules are in LiteKern X's
`docs/LITECONNEKT-PLAN.md`; this page is only what is different here.

## What's on the phone (stages 1 and 2)

- **LiteConnekt** (`apps/connekt/`): a touch app. A green card at the top for
  whatever is connected, the other paired devices under it, **Pair a Device**
  at the bottom. Tap a card to choose it: then **Turn Files Off/On** (the
  phone's permission switch, per device) and **Forget** appear. Back goes back.
- **Files**: long-press a file, **Send to PC** in the sheet (greyed for folders
  and when no computer can take files).
- **Gallery**: **Send to PC** under the open picture.
- **Receiving**: a file offered by the computer arrives as a *notification*
  ("File from Test PC"), not a window thrown over what you're doing. Opening
  it shows Save / Decline; Save counts only after a moment. Saved files go to
  `Documents/Received`, never replacing one.
- A pairing belongs to the user who made it; files go only while that user is
  logged in with the screen unlocked, and never from another user's folders.

## How it is put together

- `connekt/` and `platform/connekthost.{c,h}`: **shared with LiteKern X, and
  LiteKern X's copy is the original.** Never edit them here. Bring them up to
  date, or check, with

      bash tools/sync-connekt.sh           # copy from LiteKern X
      bash tools/sync-connekt.sh --check   # say which differ

  (The same goes for `tests/connekt/{test-connekt.sh,test-tls.sh,tls_test.c,
  fakephone.c,fakedaemon.c,attacker.c}`.) `LKX_GO` switches the few phone
  behaviours in them: the phone says it is a phone, offers are notifications,
  Gallery may send like Files.
- `lkx-connektd` is a separate small program (all network parsing, no disk, no
  screen, no input). It runs as `nobody` (65534), dropping what it has itself
  (`LKX_CONNEKT_UID/GID`), because the phone has no systemd to do it. It is
  weaker than LiteKern X's systemd sandbox: no seccomp or private /proc yet.
- `linux/overlay/usr/bin/lkx-start` starts it, once, before the shell.
  `linux/build.sh` builds it with Buildroot's compiler (OpenSSL is already in
  the phone's defconfig); if that fails the system is built without it and the
  app says "LiteConnekt isn't running on this phone".
- The system call is `SYS_CONNEKT = 100` (LiteKern X's own numbers clash with
  Go's, so a clear one is used in both). Only the LiteConnekt app may use all
  of it; Files and Gallery only STATUS and SEND.

## Known limits

- **Where the pairing's identity is kept:** the daemon's identity (what a pairing recognises it by)
  lives in its state folder: `/extras/lkx-connekt` when `/extras` is mounted, else RAM, where
  pairings would last only until a restart. On the owner's phone `/extras` is mounted, and the
  pairing survives restarts (tried). Putting it on the data disk would make that true for every
  phone.
- Pairing is by choosing a found device; there is no typing of an address yet.
- Same Wi-Fi only (no relay, no LiteAccount yet).

## Tests (in WSL)

    bash tests/connekt/test-connekt.sh   # the network side, hostile devices included
    bash tests/connekt/test-phone.sh     # the phone's desktop, by touch, with a real daemon

`test-phone.sh` builds into `build-linux/` and `build/test-connekt/`, and
uses ports 47951-47962. The pairing was tried on the owner's phone (it survives a
restart, 2 Dec 2026); what else was tried there isn't recorded.

## Where it touches Go's own files (for merging)

`kernel/{errno.h,kern86_abi.h,sys_app.c,users.c}`, `platform/{Makefile,kip.h,
main.c}`, `sdk/kern86.h`, `assets/icons.json`, `apps/files/files.c` (the sheet's
Send to PC), `apps/gallery/gallery.c` (the Send button), `linux/build.sh`,
`linux/overlay/usr/bin/lkx-start`. Everything else is new.
