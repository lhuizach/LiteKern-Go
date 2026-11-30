# Email plan

Status: **planning only** (28 Nov 2026). Nothing is built yet.

## Goal

Give LiteKern Go users email on the phone: read and send mail from a Mail app, and let the OS send its own automatic messages (receipts, alerts) without a mail client.

## What we decided

- **Users choose how their mail connects:** Google sign-in (OAuth, see [ACCOUNT-PLAN.md](ACCOUNT-PLAN.md)) or a Gmail app password. Both are offered; neither is forced.
- **Reading and sending mail on the phone** uses IMAP and SMTP over TLS:
  - IMAP: `imaps://imap.gmail.com:993`
  - SMTP: `smtps://smtp.gmail.com:465`
- **Use libcurl, loaded with `dlopen`**, the same way R3lay, Weather and Music already do. libcurl speaks `imaps://`, `smtps://` and `smtp://`, so no new library is needed.
- **Automatic OS mail** goes through a sending-only service, not Gmail.
- **Memory:** 2 GB RAM. Fetch mail when the app opens or on a manual refresh. No background polling service.

## Providers and limits

Checked 28 Nov 2026. Sources are third-party unless marked official. Confirm before launch.

| Use | Provider | Free limit | Notes |
|---|---|---|---|
| Read and send mail (user's own account) | Gmail (consumer) | About 500 recipients a day (secondhand) | Needs 2-step verification and an app password. Google's 2,000/day figure is for Workspace, not free Gmail. |
| Read and send mail | Zoho Mail | IMAP/SMTP reportedly paid-only on free | Ruled out for now. |
| Automatic OS mail | Resend | 100 a day, 3,000 a month | Sent and received both count. Sending stops at the cap. |
| Automatic OS mail | Brevo | 300 a day | Resets daily, no roll-over. |

Sources: [Gmail SMTP limits](https://serversmtp.com/limits-of-gmail-smtp-server/), [Google Workspace sending limits](https://support.google.com/a/answer/166852?hl=ur), [Zoho community](https://help.zoho.com/portal/en/community/topic/no-more-imap-pop-smtp-on-free-plans-even-on-referrals-with-no-notice?page=8), [Resend limits](https://resend.com/docs/knowledge-base/resend-sending-limits), [Brevo free plan](https://help.brevo.com/hc/en-us/articles/208580669).

## Architecture (planned)

1. **Mail engine (C, in the app):** libcurl over IMAP to list and fetch folders and messages, and over SMTP to send. A small MIME parser handles plain text first.
2. **Credentials:** kept in a file on the data disk, readable only by the shell. Never in the app binary, never in git.
3. **Local cache:** one file per folder, so the inbox opens without a network.
4. **Mail app:** inbox, read, compose, reply. Account picked from the LiteAccount or the local list (see ACCOUNT-PLAN).
5. **OS sender:** a small helper that calls Resend or Brevo for system messages. Its API key lives on the device, not in the repo.

## Phases

1. **PC test:** send one message and read the inbox from a PC with curl against Gmail. Checks credentials and TLS.
2. **Engine:** IMAP list and fetch, SMTP send, in C with `dlopen`, plus a host test.
3. **Mail app:** inbox, read and compose on the PC.
4. **Phone test:** push over ssh, then a system rebuild if the owner agrees.
5. **Attachments, contacts, signature.**
6. **OS sender** for automatic messages.

## Open questions

- Do users need more than one mail account? (Affects the storage layout.)
- How much of each message is cached offline?
- Should the OS sender send anything at all in v1, or wait until there's something to send?

## Risks

- Gmail's free daily cap is secondhand; check Google's consumer help page before relying on it.
- Gmail may block logins from unknown devices. Test with an app password first.
- Free Resend/Brevo caps can stop automatic mail on a busy day.
- Mail stored on the phone is not encrypted by default. Family use only; see the security note in ACCOUNT-PLAN.md.
