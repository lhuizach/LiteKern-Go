-- Tries the pop-ups' database side (push.sql), cheating included. Run it all as one statement, as
-- test.sql: it always ends in an error on purpose, the error's text is the report, and raising it
-- undoes everything the test made. No pop-up leaves: the call it queues is undone with the rest.
do $$
declare
    report text := '';
    failed int := 0;
    mum uuid := gen_random_uuid();
    stranger uuid := gen_random_uuid();
    secret text := repeat('s', 40);
    phone_a text := 'test-token-mum-' || repeat('a', 30);
    phone_b text := 'test-token-other-' || repeat('b', 30);
    dev uuid;
    j jsonb;
    req bigint;
    t text;
    bad record;
begin
    insert into auth.users (id, email) values (mum, 'mum@test.invalid'), (stranger, 'stranger@test.invalid');

    set local role anon;
    dev := public.fam_phone_register(secret);
    j := public.fam_phone_code(dev, secret);
    reset role;

    perform set_config('request.jwt.claims', jsonb_build_object('sub', mum, 'role', 'authenticated')::text, true);
    set local role authenticated;
    perform public.fam_parent_link(j ->> 'code');
    perform public.fam_parent_push(phone_a);
    reset role;

    perform set_config('request.jwt.claims', jsonb_build_object('sub', stranger, 'role', 'authenticated')::text, true);
    set local role authenticated;
    perform public.fam_parent_push(phone_b);
    perform public.fam_parent_push(phone_a, false);         -- someone else's: stays
    reset role;

    set local role anon;
    req := public.fam_phone_ask(dev, secret, 5, 'Snake');
    reset role;
    report := report || E'\n' || case when req is not null then 'PASS' else 'FAIL' end || '  the phone can still ask';

    set local role service_role;
    j := public.fam_push_take(req);
    report := report || E'\n' || case when j -> 'tokens' = jsonb_build_array(phone_a) and j ->> 'app' = 'Snake'
                                     then 'PASS' else 'FAIL' end || '  only the linked parent''s phone is told';
    report := report || E'\n' || case when public.fam_push_take(req) is null then 'PASS' else 'FAIL' end || '  a request rings once';
    perform public.fam_push_gone(phone_a);
    reset role;
    report := report || E'\n' || case when not exists (select 1 from fam.push where token = phone_a)
                                     then 'PASS' else 'FAIL' end || '  a dead address is dropped';

    perform set_config('request.jwt.claims', jsonb_build_object('sub', mum, 'role', 'authenticated')::text, true);
    set local role authenticated;
    for i in 1..8 loop
        perform public.fam_parent_push('test-token-many-' || repeat('c', 30) || i);
    end loop;
    reset role;
    report := report || E'\n' || case when (select count(*) from fam.push where user_id = mum) = 5
                                     then 'PASS' else 'FAIL' end || '  a parent keeps five at most';
    perform set_config('request.jwt.claims', jsonb_build_object('sub', mum, 'role', 'authenticated')::text, true);
    set local role authenticated;
    perform public.fam_parent_push('test-token-many-' || repeat('c', 30) || 8, false);
    reset role;
    report := report || E'\n' || case when (select count(*) from fam.push where user_id = mum) = 4
                                     then 'PASS' else 'FAIL' end || '  a parent can switch their own off';

    for bad in
        select * from (values
            ('anon', null::uuid, 'the phone''s key registers for pop-ups', format('select public.fam_parent_push(%L)', phone_b)),
            ('anon', null, 'the phone''s key reads who to tell', format('select public.fam_push_take(%s)', req)),
            ('authenticated', stranger, 'a stranger reads who to tell', format('select public.fam_push_take(%s)', req)),
            ('authenticated', mum, 'a parent drops someone''s address', format('select public.fam_push_gone(%L)', phone_b)),
            ('authenticated', mum, 'a parent reads the addresses', 'select count(*) from fam.push'),
            ('authenticated', mum, 'a parent points the sender elsewhere', $q$insert into fam.settings values ('push_url', 'https://example.invalid')$q$),
            ('authenticated', mum, 'a short address', $q$select public.fam_parent_push('x')$q$)
        ) as v(who, sub, what, sql)
    loop
        perform set_config('request.jwt.claims',
                           jsonb_build_object('sub', bad.sub, 'role', bad.who)::text, true);
        execute 'set local role ' || bad.who;
        begin
            execute bad.sql;
            t := 'FAIL  allowed: ';
        exception when others then
            t := 'PASS  refused: ';
        end;
        reset role;
        report := report || E'\n' || t || bad.what;
    end loop;

    failed := (length(report) - length(replace(report, 'FAIL', ''))) / 4;
    raise exception E'family pop-up test: % failed%', failed, report;
end $$;
