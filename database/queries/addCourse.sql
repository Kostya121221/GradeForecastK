INSERT INTO courses(subject,grp,year,term,control,teacher,plan)
VALUES($1,$2,$3,$4,$5,$6,CASE WHEN $5::text='pass' THEN '{"pass":60,"works":[]}'::jsonb
       ELSE '{"pass":60,"good":70,"excellent":85,"works":[]}'::jsonb END) RETURNING id;
