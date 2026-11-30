# Account plan

Status: **planning only** (28 Nov 2026). Nothing is built yet.

## Goal

Give LiteKern Go one set of sign-in choices across the whole Lite ecosystem (Go, X and apps such as R3lay), with two options for each user:

1. **LiteAccount:** a Lite account built on Supabase Auth.
2. **Google sign-in:** OAuth through the user's own Google account.

Users pick one (and can switch later). The choice also decides how their mail connects (see [EMAIL-PLAN.md](EMAIL-PLAN.md)).

## Option A: LiteAccount (Supabase Auth)

- **What it is:** one account for all Lite apps. Email and password, with email verification.
- **Built on:** Supabase Auth, with Postgres for app data (settings, contacts, message cache index). R3lay already uses Supabase, so part of this exists.
- **Free tier limits** (third-party, 28 Nov 2026): about 0.5 GB database, 1 GB file storage, 50,000 monthly users, two active projects. Free projects pause after a week of low activity. [Supabase pausing FAQ](https://supabase.com/kb/faqs/platform/free-project-pausing).
- **Verification email:** needs a custom SMTP sender. Use Resend or Brevo, not Gmail.
- **Trade-off:** we hold the accounts, so we own their security. Fine for a family device; a real risk if the repo ever goes public.

## Option B: Google sign-in (OAuth)

- **What it is:** OAuth 2.0 with a Google Cloud project we register. Users sign in with their own Google account. We never see their password.
- **Flow:** the login page opens in the Browser app (WPE WebKit). Google redirects back and the OS keeps the refresh token.
- **Gmail scopes are sensitive:** an unverified app is limited to test users and shows a warning. Verification is a formal Google review.
- **Not yet confirmed:** whether Google's device-login flow allows Gmail scopes. Check this before choosing the flow.
- **Owner action needed:** create the Google Cloud project and consent screen. This needs the owner's Google account, so the assistant can't do it.

## How the two fit together

- Account choice is stored per user on the device.
- LiteAccount users connect mail with an app password, or with Google sign-in if they also link Google.
- Google-sign-in users connect mail through OAuth, so no app password is needed.
- The OS needs no account to boot or use local apps. Accounts only unlock sync and mail.

## Security notes

- Family use only. The repo is not for public release (see CLAUDE.md).
- No secrets in git: Supabase keys, OAuth client secrets, app passwords and Resend keys stay on the device or in ignored files.
- Passwords are hashed by Supabase, not stored by us.
- Phone-side tokens are not hardened. Don't use the phone for sensitive work accounts.

## Phases (planned)

1. **Decide:** confirm the Google device-flow question and the first-run choice screen.
2. **Owner setup:** create the Supabase project (and Google Cloud project if Option B is wanted).
3. **LiteAccount:** sign-up, login, verification email, session on the phone. Test on PC first.
4. **Google sign-in:** OAuth through the Browser app. Test with a test user.
5. **Choice screen:** in first-run setup and Settings, so users pick one.
6. **Mail hookup:** connect the Mail app to whichever account the user chose.

## Open questions

- Should LiteAccount be the default, with Google as an option?
- Does the family need the same account on more than one device?
- Who holds the Supabase project (the owner's account)?
