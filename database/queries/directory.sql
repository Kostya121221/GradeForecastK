SELECT jsonb_build_object(
'users',(SELECT jsonb_agg(jsonb_build_object('login',a.login,'name',a.name,'role',role,'enabled',enabled,'locked',coalesce(locked>now(),false),'code',s.code,'group',s.grp) ORDER BY a.name) FROM accounts a LEFT JOIN students s USING(login)),
'groups',(SELECT jsonb_agg(g ORDER BY name) FROM groups g),
'subjects',(SELECT jsonb_agg(s ORDER BY name) FROM subjects s),
'history',(SELECT jsonb_agg(jsonb_build_object('code',code,'group',grp,'since',since,'until',until_at) ORDER BY since DESC) FROM memberships),
'audit',(SELECT jsonb_agg(jsonb_build_object('at',at_time,'actor',actor,'action',action,'detail',detail) ORDER BY id DESC) FROM (SELECT * FROM audit ORDER BY id DESC LIMIT 500) a));
