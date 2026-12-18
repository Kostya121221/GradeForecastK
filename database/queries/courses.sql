SELECT jsonb_build_object(
    'id', c.id, 'subject', c.subject, 'group', c.grp, 'teacher', c.teacher,
    'term', c.term, 'year', c.year, 'control', c.control, 'closed', c.closed,
    'revision', c.revision, 'teacherName', a.name,
    'plan', CASE WHEN NOT e.active AND e.scores <@ '[{"state":"pending","points":null}]'::jsonb
                 THEN '{}'::jsonb ELSE c.plan END,
    'lessons', CASE WHEN NOT e.active THEN (
        SELECT coalesce(jsonb_agg(item ORDER BY n), '[]'::jsonb)
        FROM jsonb_array_elements(c.lessons) WITH ORDINALITY AS lesson(item, n)
        WHERE n <= jsonb_array_length(e.attendance)
    ) ELSE c.lessons END
)
FROM courses c
JOIN accounts a ON a.login = c.teacher
LEFT JOIN students s ON s.login = who()
LEFT JOIN enrollments e ON e.course = c.id AND e.code = s.code
WHERE (NOT c.closed OR is_admin() OR current_setting('gf.role') = 'student')
  AND ($1::int = 0 OR c.id = $1::int)
ORDER BY c.year DESC, c.term DESC, c.subject, c.grp;
