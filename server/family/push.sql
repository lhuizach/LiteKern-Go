-- LiteKern Go family controls, phase 3 step 5: pop-ups on the parents' phones (docs/FAMILY-PLAN.md).
-- Run once, after schema.sql. When the phone asks for more time, the database calls the function
-- fam-push (supabase/functions/fam-push), which sends the pop-up through Firebase.
--
-- It stays off until the function's address is saved (not in this file: the repository is public):
--   insert into fam.settings values ('push_url', 'https://<project>.supabase.co/functions/v1/fam-push');

create extension if not exists pg_net;

create table fam.push (                         -- where a parent's phone can be reached
    token   text primary key,                   -- Firebase's address for one installed app
    user_id uuid not null references auth.users on delete cascade,
    seen_at timestamptz not null default clock_timestamp()      -- not now(): newest must stay newest
);
create index on fam.push (user_id);

create table fam.settings (
    name  text primary key,
    value text not null
);

alter table fam.requests add column pushed_at timestamptz;      -- its pop-up has been taken for sending

alter table fam.push     enable row level security;
alter table fam.settings enable row level security;

-- A signed-in parent's app: reach me here (p_on), or not any more.
create function public.fam_parent_push(p_token text, p_on boolean default true) returns void
language plpgsql security definer set search_path = '' as $$
declare
    me uuid := auth.uid();
begin
    if me is null then
        raise exception 'sign in first' using errcode = '42501';
    end if;
    if p_token is null or length(p_token) < 20 or length(p_token) > 4096 then
        raise exception 'token' using errcode = '22023';
    end if;
    if not coalesce(p_on, true) then
        delete from fam.push where token = p_token and user_id = me;
        return;
    end if;
    -- an installed app has one token: whoever is signed in on it now gets its pop-ups
    insert into fam.push (token, user_id) values (p_token, me)
        on conflict (token) do update set user_id = excluded.user_id, seen_at = clock_timestamp();
    delete from fam.push where user_id = me
        and token not in (select h.token from fam.push h where h.user_id = me order by h.seen_at desc limit 5);
end $$;

-- For the sender only. Takes a fresh, unanswered request, once, and says who to tell.
create function public.fam_push_take(p_request bigint) returns jsonb
language plpgsql security definer set search_path = '' as $$
declare
    r fam.requests;
begin
    update fam.requests set pushed_at = now()
        where id = p_request and pushed_at is null and answered_at is null
          and created_at > now() - interval '10 minutes'
        returning * into r;
    if r.id is null then
        return null;
    end if;
    return jsonb_build_object('reason', r.reason, 'app', r.app,
        'tokens', coalesce((select jsonb_agg(h.token) from fam.push h
                            join fam.parents p on p.user_id = h.user_id
                            where p.device_id = r.device_id), '[]'));
end $$;

-- For the sender only: Firebase says this app is gone.
create function public.fam_push_gone(p_token text) returns void
language sql security definer set search_path = '' as $$
    delete from fam.push where token = p_token
$$;

-- A new request calls the sender. Nothing here may stop the phone's request from being kept.
create function fam.ring() returns trigger
language plpgsql security definer set search_path = '' as $$
declare
    url text;
begin
    select s.value into url from fam.settings s where s.name = 'push_url';
    if url is not null then
        perform net.http_post(url := url, body := jsonb_build_object('request', new.id),
                              timeout_milliseconds := 10000);
    end if;
    return new;
exception when others then
    return new;
end $$;

create trigger ring after insert on fam.requests for each row execute function fam.ring();

revoke all on function fam.ring() from public, anon, authenticated;
revoke all on function public.fam_parent_push(text, boolean), public.fam_push_take(bigint),
    public.fam_push_gone(text) from public, anon, authenticated;
grant execute on function public.fam_parent_push(text, boolean) to authenticated;
grant execute on function public.fam_push_take(bigint), public.fam_push_gone(text) to service_role;
