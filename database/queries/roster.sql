SELECT jsonb_build_object('code',s.code,'name',a.name,'attendance',e.attendance,
       'scores',CASE WHEN e.scores <@ '[{"state":"pending","points":null}]'::jsonb THEN '[]'::jsonb ELSE e.scores END,
       'final',coalesce(to_jsonb(e.final),to_jsonb(e.credit)),'active',e.active)
FROM enrollments e JOIN students s USING(code) JOIN accounts a USING(login)
WHERE e.course=$1 AND (e.active OR s.login=who()) ORDER BY a.name,s.code;
