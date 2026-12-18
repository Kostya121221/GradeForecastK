\set ON_ERROR_STOP on
BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY;
SET LOCAL row_security = off;
SET LOCAL search_path = pg_catalog, grade_forecast;
SET LOCAL DateStyle = 'ISO, YMD';
SET LOCAL statement_timeout = '60s';
COPY (
    WITH selection AS (
        SELECT :'subject'::text AS subject, :'grp'::text AS grp, :'term'::integer AS term
    ), works AS (
        SELECT w.* FROM course_works w JOIN selection USING(subject,term)
    ), records AS (
        SELECT r.id, s.student_code, s.full_name, r.grade, r.attendance, r.labs
        FROM academic_records r JOIN students s ON s.id=r.student_id
        JOIN selection f ON f.subject=r.subject AND f.term=r.term AND f.grp=s.group_name
    )
    SELECT jsonb_build_object(
        'version','2.1','group',f.grp,'subject',f.subject,'term',f.term,
        'pass_points',p.pass_points,
        'works',coalesce((SELECT jsonb_agg(jsonb_build_object(
            'name',name,'max',max_points,'due',coalesce(due_date::text,''),
            'required',required) ORDER BY position) FROM works),'[]'::jsonb),
        'students',coalesce((SELECT jsonb_agg(jsonb_build_object(
            'code',r.student_code,'name',r.full_name,'grade',r.grade,
            'attendance',r.attendance,'labs',r.labs,
            'points',coalesce((SELECT jsonb_agg(v.points ORDER BY w.position)
                FROM works w LEFT JOIN work_scores v ON v.work_id=w.id AND v.record_id=r.id),'[]'::jsonb)
        ) ORDER BY r.student_code) FROM records r),'[]'::jsonb)
    )
    FROM selection f LEFT JOIN course_plans p USING(subject,term)
    WHERE EXISTS(SELECT FROM records) OR
        (p.pass_points IS NOT NULL AND EXISTS (
            SELECT FROM assignments a WHERE a.group_name=f.grp AND a.subject=f.subject AND a.term=f.term))
) TO STDOUT WITH (FORMAT csv, ENCODING 'UTF8');
COMMIT;
