-- LiteKern Go family controls, phase 3: the server (docs/FAMILY-PLAN.md).
--
-- For a Supabase project of its own. The server is a mailbox between the parents and the phone: the
-- phone reports how things stand, parents leave commands, the phone's shell checks and carries them
-- out. It never holds the parents' PIN, and the shell stays the only thing that enforces.
--
-- The tables are in a schema the API doesn't serve, with row security on and no policies, so the
-- only way in is the functions at the end:
--   the phone (the publishable key, role anon) proves itself with a secret only it holds;
--   a parent (signed in, role authenticated) sees and changes only a phone they linked with the
--   one-time code it showed behind the PIN.
-- No keys, addresses or secrets belong in this file: the repository is public.

create extension if not exists pgcrypto with schema extensions;

create schema if not exists fam;
revoke all on schema fam from public, anon, authenticated;

create table fam.devices (
    id          uuid primary key default gen_random_uuid(),
    secret_hash bytea not null,
    created_at  timestamptz not null default now(),
    seen_at     timestamptz,                    -- the phone's last check-in
    state       jsonb                           -- what it reported then
);

create table fam.parents (
    device_id uuid not null references fam.devices on delete cascade,
    user_id   uuid not null references auth.users on delete cascade,
    linked_at timestamptz not null default now(),
    primary key (device_id, user_id)
);
create index on fam.parents (user_id);

create table fam.codes (                        -- one live code a phone, used once
    device_id  uuid primary key references fam.devices on delete cascade,
    code_hash  bytea not null unique,
    expires_at timestamptz not null
);

create table fam.tries (                        -- wrong codes, to slow guessing down
    user_id uuid not null references auth.users on delete cascade,
    at      timestamptz not null default now()
);
create index on fam.tries (at);

create table fam.commands (                     -- a parent's change, until the phone has taken it
    id         bigint generated always as identity primary key,
    device_id  uuid not null references fam.devices on delete cascade,
    user_id    uuid not null references auth.users on delete cascade,
    op         int not null,                    -- K86_FAMCTL_*, or 100: reset the controls
    a          int not null default 0,
    b          int not null default 0,
    c          int not null default 0,
    d          int not null default 0,
    app        text not null default '',
    created_at timestamptz not null default now(),
    done_at    timestamptz,
    result     int                              -- the phone's: 0, or its error; -1000: too old
);
create index on fam.commands (device_id, done_at);
create index on fam.commands (user_id);

create table fam.requests (                     -- "ask for more time"
    id          bigint generated always as identity primary key,
    device_id   uuid not null references fam.devices on delete cascade,
    reason      int not null,                   -- K86_FAM_*
    app         text not null default '',
    created_at  timestamptz not null default now(),
    answered_at timestamptz,
    answered_by uuid references auth.users on delete set null,
    minutes     int,                            -- 0: no
    seen_at     timestamptz                     -- the phone has the answer
);
create index on fam.requests (device_id, created_at);
create index on fam.requests (answered_by);

alter table fam.devices  enable row level security;
alter table fam.parents  enable row level security;
alter table fam.codes    enable row level security;
alter table fam.tries    enable row level security;
alter table fam.commands enable row level security;
alter table fam.requests enable row level security;

-- --- inside --------------------------------------------------------------------------------------

create function fam.phone(p_device uuid, p_secret text) returns void
language plpgsql set search_path = '' as $$
begin
    if not exists (select 1 from fam.devices d
                   where d.id = p_device and d.secret_hash = sha256(convert_to(p_secret, 'UTF8'))) then
        raise exception 'not this phone' using errcode = '28000';
    end if;
end $$;

create function fam.parent(p_device uuid) returns uuid
language plpgsql set search_path = '' as $$
declare
    me uuid := auth.uid();
begin
    if me is null or not exists (select 1 from fam.parents p where p.device_id = p_device and p.user_id = me) then
        raise exception 'not linked to this phone' using errcode = '42501';
    end if;
    return me;
end $$;

-- --- the phone ------------------------------------------------------------------------------------

create function public.fam_phone_register(p_secret text) returns uuid
language plpgsql security definer set search_path = '' as $$
declare
    made uuid;
begin
    if p_secret is null or length(p_secret) < 32 or length(p_secret) > 128 then
        raise exception 'secret' using errcode = '22023';
    end if;
    -- a phone nobody linked within a day is forgotten, and only so many may wait
    delete from fam.devices d where d.created_at < now() - interval '1 day'
        and not exists (select 1 from fam.parents p where p.device_id = d.id);
    if (select count(*) from fam.devices d
        where not exists (select 1 from fam.parents p where p.device_id = d.id)) >= 50 then
        raise exception 'too many waiting' using errcode = '53400';
    end if;
    insert into fam.devices (secret_hash) values (sha256(convert_to(p_secret, 'UTF8'))) returning id into made;
    return made;
end $$;

-- The code the phone shows, behind the parents' PIN: 8 digits, 10 minutes, once.
create function public.fam_phone_code(p_device uuid, p_secret text) returns jsonb
language plpgsql security definer set search_path = '' as $$
declare
    code text;
begin
    perform fam.phone(p_device, p_secret);
    code := lpad(((('x' || encode(extensions.gen_random_bytes(4), 'hex'))::bit(32)::bigint) % 100000000)::text, 8, '0');
    delete from fam.codes where expires_at < now();
    insert into fam.codes (device_id, code_hash, expires_at)
        values (p_device, sha256(convert_to(code, 'UTF8')), now() + interval '10 minutes')
        on conflict (device_id) do update set code_hash = excluded.code_hash, expires_at = excluded.expires_at;
    return jsonb_build_object('code', code, 'seconds', 600);
end $$;

-- Takes every parent off this phone (on the phone, behind the PIN).
create function public.fam_phone_unlink(p_device uuid, p_secret text) returns void
language plpgsql security definer set search_path = '' as $$
begin
    perform fam.phone(p_device, p_secret);
    delete from fam.parents where device_id = p_device;
    delete from fam.codes where device_id = p_device;
    delete from fam.commands where device_id = p_device;
    delete from fam.requests where device_id = p_device;
end $$;

-- A check-in. p_state: how things stand (kept for the parents). p_done: [{"id":, "result":}] for the
-- commands carried out. p_seen: the answered requests it has taken. Back: what's waiting for it.
create function public.fam_phone_sync(p_device uuid, p_secret text, p_state jsonb default null,
                                      p_done jsonb default '[]', p_seen bigint[] default '{}') returns jsonb
language plpgsql security definer set search_path = '' as $$
begin
    perform fam.phone(p_device, p_secret);
    if pg_column_size(p_state) > 32768 or pg_column_size(p_done) > 32768 then
        raise exception 'too big' using errcode = '22023';
    end if;
    update fam.devices set seen_at = now(), state = coalesce(p_state, state) where id = p_device;
    update fam.commands c set done_at = now(), result = x.result
        from jsonb_to_recordset(coalesce(p_done, '[]')) as x(id bigint, result int)
        where c.id = x.id and c.device_id = p_device and c.done_at is null;
    update fam.requests set seen_at = now()
        where device_id = p_device and answered_at is not null and id = any (coalesce(p_seen, '{}'));
    -- bonus time is for the day it was given: one that waited too long isn't delivered
    update fam.commands set done_at = now(), result = -1000
        where device_id = p_device and done_at is null and op = 9 and created_at < now() - interval '12 hours';
    delete from fam.commands where device_id = p_device and created_at < now() - interval '30 days';
    delete from fam.requests where device_id = p_device and created_at < now() - interval '30 days';
    return jsonb_build_object(
        'parents', coalesce((select jsonb_agg(u.email order by p.linked_at) from fam.parents p
                             join auth.users u on u.id = p.user_id where p.device_id = p_device), '[]'),
        'commands', coalesce((select jsonb_agg(to_jsonb(q) order by q.id) from (
                        select c.id, c.op, c.a, c.b, c.c, c.d, c.app from fam.commands c
                        where c.device_id = p_device and c.done_at is null order by c.id limit 50) q), '[]'),
        'answers', coalesce((select jsonb_agg(to_jsonb(q) order by q.id) from (
                        select r.id, r.reason, r.app, r.minutes from fam.requests r
                        where r.device_id = p_device and r.answered_at is not null and r.seen_at is null
                          and r.answered_at > now() - interval '12 hours'
                        order by r.id limit 20) q), '[]'));
end $$;

create function public.fam_phone_ask(p_device uuid, p_secret text, p_reason int, p_app text default '') returns bigint
language plpgsql security definer set search_path = '' as $$
declare
    made bigint;
begin
    perform fam.phone(p_device, p_secret);
    if p_reason is null or p_reason < 1 or p_reason > 6 or length(coalesce(p_app, '')) > 31 then
        raise exception 'request' using errcode = '22023';
    end if;
    if not exists (select 1 from fam.parents where device_id = p_device) then
        raise exception 'no parent linked' using errcode = '55000';
    end if;
    select id into made from fam.requests
        where device_id = p_device and reason = p_reason and app = coalesce(p_app, '')
          and answered_at is null and created_at > now() - interval '2 hours'
        order by id desc limit 1;
    if made is not null then
        return made;                            -- asked already
    end if;
    if (select count(*) from fam.requests where device_id = p_device and created_at > now() - interval '1 day') >= 20 then
        raise exception 'asked enough today' using errcode = '53400';
    end if;
    insert into fam.requests (device_id, reason, app) values (p_device, p_reason, coalesce(p_app, ''))
        returning id into made;
    return made;
end $$;

-- --- the parents -----------------------------------------------------------------------------------

create function public.fam_parent_link(p_code text) returns jsonb
language plpgsql security definer set search_path = '' as $$
declare
    me uuid := auth.uid();
    dev uuid;
begin
    if me is null then
        raise exception 'sign in first' using errcode = '42501';
    end if;
    delete from fam.tries where at < now() - interval '1 hour';
    -- 5 wrong ones an hour for one sign-in, and 50 in ten minutes from everybody together
    if (select count(*) from fam.tries where user_id = me) >= 5
       or (select count(*) from fam.tries where at > now() - interval '10 minutes') >= 50 then
        return jsonb_build_object('ok', false, 'why', 'wait');
    end if;
    select device_id into dev from fam.codes
        where code_hash = sha256(convert_to(coalesce(p_code, ''), 'UTF8')) and expires_at > now()
        for update;
    if dev is null then
        insert into fam.tries (user_id) values (me);        -- kept: this returns, it doesn't raise
        return jsonb_build_object('ok', false, 'why', 'code');
    end if;
    if (select count(*) from fam.parents where device_id = dev and user_id <> me) >= 4 then
        return jsonb_build_object('ok', false, 'why', 'full');
    end if;
    insert into fam.parents (device_id, user_id) values (dev, me) on conflict do nothing;
    delete from fam.codes where device_id = dev;
    return jsonb_build_object('ok', true, 'device', dev);
end $$;

create function public.fam_parent_overview() returns jsonb
language sql security definer set search_path = '' stable as $$
    select coalesce(jsonb_agg(jsonb_build_object(
        'device', d.id,
        'seen_at', d.seen_at,
        'state', d.state,
        'parents', (select count(*) from fam.parents p2 where p2.device_id = d.id),
        'commands', coalesce((select jsonb_agg(to_jsonb(q) order by q.id desc) from (
                        select c.id, c.op, c.a, c.b, c.c, c.d, c.app, c.created_at, c.done_at, c.result
                        from fam.commands c where c.device_id = d.id order by c.id desc limit 20) q), '[]'),
        'requests', coalesce((select jsonb_agg(to_jsonb(q) order by q.id desc) from (
                        select r.id, r.reason, r.app, r.created_at, r.answered_at, r.minutes
                        from fam.requests r where r.device_id = d.id and r.created_at > now() - interval '1 day'
                        order by r.id desc limit 20) q), '[]')
    ) order by p.linked_at), '[]')
    from fam.parents p join fam.devices d on d.id = p.device_id
    where p.user_id = auth.uid()
$$;

create function public.fam_parent_command(p_device uuid, p_op int, p_a int default 0, p_b int default 0,
                                          p_c int default 0, p_d int default 0, p_app text default '') returns bigint
language plpgsql security definer set search_path = '' as $$
declare
    me uuid := fam.parent(p_device);
    made bigint;
begin
    -- never 2: the PIN is set on the phone and never leaves it
    if p_op is null or p_op not in (3, 4, 5, 6, 7, 8, 9, 100) or length(coalesce(p_app, '')) > 31 then
        raise exception 'command' using errcode = '22023';
    end if;
    if (select count(*) from fam.commands where device_id = p_device and done_at is null) >= 100 then
        raise exception 'too many waiting' using errcode = '53400';
    end if;
    insert into fam.commands (device_id, user_id, op, a, b, c, d, app)
        values (p_device, me, p_op, coalesce(p_a, 0), coalesce(p_b, 0), coalesce(p_c, 0), coalesce(p_d, 0),
                coalesce(p_app, ''))
        returning id into made;
    return made;
end $$;

-- minutes: 0 says no. The first answer stands; false if there was one already.
create function public.fam_parent_answer(p_request bigint, p_minutes int) returns boolean
language plpgsql security definer set search_path = '' as $$
declare
    dev uuid;
    me uuid;
begin
    select device_id into dev from fam.requests where id = p_request;
    me := fam.parent(dev);
    if p_minutes is null or p_minutes < 0 or p_minutes > 120 then
        raise exception 'minutes' using errcode = '22023';
    end if;
    update fam.requests set answered_at = now(), answered_by = me, minutes = p_minutes
        where id = p_request and answered_at is null;
    return found;
end $$;

create function public.fam_parent_leave(p_device uuid) returns void
language plpgsql security definer set search_path = '' as $$
declare
    me uuid := fam.parent(p_device);
begin
    delete from fam.commands where device_id = p_device and user_id = me and done_at is null;
    delete from fam.parents where device_id = p_device and user_id = me;
end $$;

-- --- who may call what ----------------------------------------------------------------------------

revoke all on function fam.phone(uuid, text), fam.parent(uuid) from public, anon, authenticated;

revoke all on function public.fam_phone_register(text), public.fam_phone_code(uuid, text),
    public.fam_phone_unlink(uuid, text), public.fam_phone_sync(uuid, text, jsonb, jsonb, bigint[]),
    public.fam_phone_ask(uuid, text, int, text), public.fam_parent_link(text), public.fam_parent_overview(),
    public.fam_parent_command(uuid, int, int, int, int, int, text), public.fam_parent_answer(bigint, int),
    public.fam_parent_leave(uuid) from public, anon, authenticated;

grant execute on function public.fam_phone_register(text), public.fam_phone_code(uuid, text),
    public.fam_phone_unlink(uuid, text), public.fam_phone_sync(uuid, text, jsonb, jsonb, bigint[]),
    public.fam_phone_ask(uuid, text, int, text) to anon;

grant execute on function public.fam_parent_link(text), public.fam_parent_overview(),
    public.fam_parent_command(uuid, int, int, int, int, int, text), public.fam_parent_answer(bigint, int),
    public.fam_parent_leave(uuid) to authenticated;
