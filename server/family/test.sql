-- Tries the family server (schema.sql), cheating included. Run it all as one statement in the SQL
-- editor (or execute_sql). It always ends in an error on purpose: the error's text is the report, and
-- raising it undoes everything the test made.
do $$
declare
    report text := '';
    failed int := 0;
    mum uuid := gen_random_uuid();
    stranger uuid := gen_random_uuid();
    secret text := repeat('s', 40);
    dev uuid;
    j jsonb;
    code text;
    n bigint;
    req bigint;
    t text;
    -- statements that must be refused: who runs it, what it is, the SQL
    bad record;
begin
    insert into auth.users (id, email) values (mum, 'mum@test.invalid'), (stranger, 'stranger@test.invalid');

    set local role anon;
    dev := public.fam_phone_register(secret);
    code := public.fam_phone_code(dev, secret) ->> 'code';
    reset role;

    -- a parent links with the code, once
    set local role authenticated;
    perform set_config('request.jwt.claims', jsonb_build_object('sub', mum, 'role', 'authenticated')::text, true);
    j := public.fam_parent_link('not a code');
    report := report || E'\n' || case when j ->> 'why' = 'code' then 'PASS' else 'FAIL' end || '  a wrong code is refused';
    j := public.fam_parent_link(code);
    report := report || E'\n' || case when (j ->> 'ok')::boolean then 'PASS' else 'FAIL' end || '  the phone''s code links a parent';
    n := public.fam_parent_command(dev, 8, 1);
    perform public.fam_parent_command(dev, 9, 30);
    reset role;

    perform set_config('request.jwt.claims', jsonb_build_object('sub', stranger, 'role', 'authenticated')::text, true);
    set local role authenticated;
    j := public.fam_parent_link(code);
    report := report || E'\n' || case when j ->> 'why' = 'code' then 'PASS' else 'FAIL' end || '  a used code links nobody else';
    report := report || E'\n' || case when public.fam_parent_overview() = '[]'::jsonb then 'PASS' else 'FAIL' end || '  a stranger sees no phone';
    for i in 1..6 loop
        j := public.fam_parent_link('0000000' || i);
    end loop;
    report := report || E'\n' || case when j ->> 'why' = 'wait' then 'PASS' else 'FAIL' end || '  guessing codes makes a wait';
    reset role;

    -- the phone hears the commands, reports, asks
    set local role anon;
    j := public.fam_phone_sync(dev, secret, '{"today": 60}');
    report := report || E'\n' || case when jsonb_array_length(j -> 'commands') = 2 and j -> 'parents' = '["mum@test.invalid"]'::jsonb
                                     then 'PASS' else 'FAIL' end || '  the phone gets the commands and who is linked';
    j := public.fam_phone_sync(dev, secret, null, jsonb_build_array(jsonb_build_object('id', n, 'result', 0)));
    report := report || E'\n' || case when jsonb_array_length(j -> 'commands') = 1 then 'PASS' else 'FAIL' end || '  a command done is not sent again';
    req := public.fam_phone_ask(dev, secret, 3);
    report := report || E'\n' || case when public.fam_phone_ask(dev, secret, 3) = req then 'PASS' else 'FAIL' end || '  asking twice is one request';
    reset role;

    perform set_config('request.jwt.claims', jsonb_build_object('sub', mum, 'role', 'authenticated')::text, true);
    set local role authenticated;
    j := public.fam_parent_overview();
    report := report || E'\n' || case when j -> 0 -> 'state' ->> 'today' = '60' and jsonb_array_length(j -> 0 -> 'requests') = 1
                                     then 'PASS' else 'FAIL' end || '  the parent sees the state and the request';
    report := report || E'\n' || case when public.fam_parent_answer(req, 15) and not public.fam_parent_answer(req, 0)
                                     then 'PASS' else 'FAIL' end || '  the first answer stands';
    reset role;

    set local role anon;
    j := public.fam_phone_sync(dev, secret, null, '[]', array[]::bigint[]);
    report := report || E'\n' || case when j -> 'answers' -> 0 ->> 'minutes' = '15' then 'PASS' else 'FAIL' end || '  the phone gets the answer';
    j := public.fam_phone_sync(dev, secret, null, '[]', array[req]);
    report := report || E'\n' || case when j -> 'answers' = '[]'::jsonb then 'PASS' else 'FAIL' end || '  ... once';
    reset role;

    -- what must be refused
    for bad in
        select * from (values
            ('anon', null::uuid, 'the phone''s key reads the devices table', 'select count(*) from fam.devices'),
            ('anon', null, 'the phone''s key writes a command into the table', format('insert into fam.commands (device_id, user_id, op) values (%L, %L, 9)', dev, mum)),
            ('anon', null, 'the phone''s key leaves a command as a parent', format('select public.fam_parent_command(%L, 9, 60)', dev)),
            ('anon', null, 'the phone''s key answers its own request', format('select public.fam_parent_answer(%s, 60)', req)),
            ('anon', null, 'the phone''s key reads the parents'' overview', 'select public.fam_parent_overview()'),
            ('anon', null, 'a wrong secret checks in', format('select public.fam_phone_sync(%L, %L)', dev, repeat('x', 40))),
            ('anon', null, 'a wrong secret takes the parents off', format('select public.fam_phone_unlink(%L, %L)', dev, repeat('x', 40))),
            ('authenticated', stranger, 'a stranger commands the phone', format('select public.fam_parent_command(%L, 3, 0)', dev)),
            ('authenticated', stranger, 'a stranger answers a request', format('select public.fam_parent_answer(%s, 60)', req)),
            ('authenticated', stranger, 'a stranger reads the devices table', 'select count(*) from fam.devices'),
            ('authenticated', mum, 'a parent sets the PIN from afar', format('select public.fam_parent_command(%L, 2)', dev)),
            ('authenticated', mum, 'a parent writes into the table directly', format('update fam.devices set state = null where id = %L', dev))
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

    set local role anon;
    perform public.fam_phone_unlink(dev, secret);
    reset role;
    perform set_config('request.jwt.claims', jsonb_build_object('sub', mum, 'role', 'authenticated')::text, true);
    set local role authenticated;
    report := report || E'\n' || case when public.fam_parent_overview() = '[]'::jsonb then 'PASS' else 'FAIL' end || '  unlinked on the phone, the parent sees nothing';
    reset role;

    failed := (length(report) - length(replace(report, 'FAIL', ''))) / 4;
    raise exception E'family server test: % failed%', failed, report;
end $$;
