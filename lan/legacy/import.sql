\set ON_ERROR_STOP on
BEGIN;
SET LOCAL lock_timeout='5s';
SET LOCAL statement_timeout='60s';
SET LOCAL search_path=pg_catalog,pg_temp;
CREATE TEMP TABLE source21 (payload jsonb NOT NULL) ON COMMIT DROP;
\copy source21(payload) FROM pstdin WITH (FORMAT csv, ENCODING 'UTF8')
CREATE TEMP TABLE options21 AS SELECT :'year'::integer AS school_year;
LOCK TABLE gf.courses, gf.enrollments, gf.students, gf.accounts, gf.groups IN SHARE ROW EXCLUSIVE MODE;
CREATE TABLE IF NOT EXISTS gf.legacy_21 (
    course integer PRIMARY KEY REFERENCES gf.courses,
    imported_at timestamptz NOT NULL DEFAULT now(),
    source_data jsonb NOT NULL
);
REVOKE ALL ON gf.legacy_21 FROM PUBLIC, gf_app;
DO $$
DECLARE
    data jsonb;
    dest integer;
    school integer;
    source_row jsonb;
    task jsonb;
    tasks jsonb := '[]';
    marks jsonb;
    points jsonb;
    total integer := 0;
    threshold integer;
    good integer;
    maximum integer;
    checked integer := 0;
    n integer := 0;
    legacy_points integer;
    pos integer;
BEGIN
    SELECT payload INTO STRICT data FROM source21;
    SELECT school_year INTO STRICT school FROM options21;
    IF data->>'version' IS DISTINCT FROM '2.1'
       OR jsonb_typeof(data->'works') IS DISTINCT FROM 'array'
       OR jsonb_typeof(data->'students') IS DISTINCT FROM 'array'
       OR NOT data ? 'pass_points' THEN
        RAISE EXCEPTION 'Неизвестный формат выгрузки';
    END IF;
    SELECT c.id INTO dest FROM gf.courses c JOIN gf.groups g ON g.name=c.grp
    WHERE c.year=school AND c.subject=data->>'subject' AND c.grp=data->>'group'
      AND c.term=(data->>'term')::integer AND NOT c.closed AND NOT g.archived
      AND c.lessons='[]' AND c.plan IN ('{"pass":60,"good":70,"excellent":85,"works":[]}'::jsonb,'{"pass":60,"works":[]}'::jsonb);
    IF dest IS NULL OR EXISTS (SELECT FROM gf.legacy_21 WHERE course=dest)
       OR EXISTS (SELECT FROM gf.enrollments WHERE course=dest AND
                  (NOT active OR scores<>'[]' OR attendance<>'[]' OR final IS NOT NULL OR credit IS NOT NULL)) THEN
        RAISE EXCEPTION 'Создайте пустой курс с совпадающими годом, группой, дисциплиной и семестром. Повторный перенос запрещён';
    END IF;
    IF jsonb_array_length(data->'works')>30 OR
       (jsonb_array_length(data->'works')=0 AND jsonb_array_length(data->'students')=0) THEN
        RAISE EXCEPTION 'Пустая выгрузка или слишком много работ';
    END IF;
    FOR task IN SELECT value FROM jsonb_array_elements(data->'works') LOOP
        maximum := (task->>'max')::integer;
        IF maximum IS NULL OR maximum NOT BETWEEN 1 AND 1000 OR
           jsonb_typeof(task->'required') IS DISTINCT FROM 'boolean' OR
           jsonb_typeof(task->'name') IS DISTINCT FROM 'string' OR
           length(btrim(task->>'name')) NOT BETWEEN 1 AND 120 OR
           task->>'name' ~ '[[:cntrl:]]|^[[:space:]]*[=+@-]' OR
           jsonb_typeof(task->'due') IS DISTINCT FROM 'string' OR
           ((task->>'due')<>'' AND ((task->>'due') !~ '^[0-9]{4}-[0-9]{2}-[0-9]{2}$' OR
              to_char((task->>'due')::date,'YYYY-MM-DD')<>task->>'due')) OR
           EXISTS(SELECT FROM jsonb_array_elements(tasks) t WHERE lower(t->>'name')=lower(task->>'name')) THEN
            RAISE EXCEPTION 'Старый план несовместим с требованиями новой версии';
        END IF;
        total := total+maximum;
        tasks := tasks || jsonb_build_array(jsonb_build_object('name',task->>'name',
                 'max',maximum,'required',task->'required','due',task->>'due','type','Другое'));
    END LOOP;
    legacy_points := (data->>'pass_points')::integer;
    IF total>0 THEN
        SELECT max(p) INTO threshold FROM generate_series(1,(SELECT CASE WHEN control='pass' THEN 100 ELSE 98 END FROM gf.courses WHERE id=dest)) p
          WHERE (total*p+99)/100=legacy_points;
        IF threshold IS NULL THEN
            RAISE EXCEPTION 'Невозможно точно сохранить проходной балл в процентной шкале';
        END IF;
        good := greatest(70,threshold+1);
        UPDATE gf.courses SET plan=jsonb_build_object('works',tasks,'pass',threshold) ||
            CASE WHEN control='pass' THEN '{}'::jsonb ELSE
            jsonb_build_object('good',good,'excellent',greatest(85,good+1)) END WHERE id=dest;
    ELSIF legacy_points IS NOT NULL THEN
        RAISE EXCEPTION 'В старом плане нет работ';
    END IF;
    IF (SELECT count(DISTINCT value->>'code') FROM jsonb_array_elements(data->'students'))
         <>jsonb_array_length(data->'students') THEN
        RAISE EXCEPTION 'Пропущен или повторяется номер зачётной книжки';
    END IF;
    FOR source_row IN SELECT value FROM jsonb_array_elements(data->'students') LOOP
        n := n+1;
        IF NOT EXISTS (SELECT FROM gf.students s JOIN gf.accounts a USING(login)
            JOIN gf.enrollments e USING(code) WHERE e.course=dest AND s.code=source_row->>'code'
              AND s.grp=data->>'group' AND a.name=source_row->>'name' AND a.role='student')
           OR jsonb_typeof(source_row->'points') IS DISTINCT FROM 'array'
           OR jsonb_array_length(source_row->'points')<>jsonb_array_length(tasks)
           OR coalesce((source_row->>'grade')::integer,0) NOT BETWEEN 2 AND 5
           OR coalesce((source_row->>'attendance')::integer,-1) NOT BETWEEN 0 AND 100
           OR coalesce((source_row->>'labs')::integer,-1) NOT BETWEEN 0 AND 30 THEN
            RAISE EXCEPTION 'Проверьте зачисление, номер, ФИО и показатели студента в строке %', n;
        END IF;
        marks := '[]';
        pos := 0;
        FOR points IN SELECT value FROM jsonb_array_elements(source_row->'points') LOOP
            IF points='null'::jsonb THEN
                marks := marks || jsonb_build_array(jsonb_build_object('state','pending','points',NULL));
            ELSE
                IF jsonb_typeof(points)<>'number' OR (points::text)::integer NOT BETWEEN 0 AND (tasks->pos->>'max')::integer THEN
                    RAISE EXCEPTION 'Недопустимый балл в строке %', n;
                END IF;
                marks := marks || jsonb_build_array(jsonb_build_object('state','graded','points',points));
                checked := checked+1;
            END IF;
            pos := pos+1;
        END LOOP;
        IF marks @> '[{"state":"graded"}]'::jsonb THEN
            UPDATE gf.enrollments SET scores=marks WHERE course=dest AND code=source_row->>'code';
        END IF;
    END LOOP;
    INSERT INTO gf.legacy_21(course,source_data) VALUES(dest,data);
    UPDATE gf.courses SET revision=revision+1 WHERE id=dest;
    INSERT INTO gf.audit(actor,action,detail) VALUES('postgres','Перенос из 2.1',
       jsonb_build_object('course',dest,'students',n,'scores',checked));
    RAISE NOTICE 'Год %, группа %, дисциплина %, семестр %. Студентов %, выставленных баллов %, работ %, порог % процентов',
        school,data->>'group',data->>'subject',data->>'term',n,checked,jsonb_array_length(tasks),threshold;
END
$$;
\if :apply
COMMIT;
\else
ROLLBACK;
\endif
