BEGIN;
REVOKE ALL ON DATABASE gradeforecast FROM PUBLIC;
GRANT CONNECT ON DATABASE gradeforecast TO gf_app;
REVOKE ALL ON SCHEMA public FROM PUBLIC;
CREATE SCHEMA gf;
GRANT USAGE ON SCHEMA gf TO gf_app;
ALTER ROLE gf_app SET search_path = gf,pg_catalog;
ALTER ROLE gf_app SET statement_timeout='8s';
ALTER ROLE gf_app SET idle_in_transaction_session_timeout='30s';
ALTER ROLE gf_app SET lock_timeout='3s';
ALTER ROLE gf_app SET log_parameter_max_length='0';
ALTER ROLE gf_app SET log_parameter_max_length_on_error='0';
CREATE EXTENSION pgcrypto WITH SCHEMA gf;
SET search_path=gf,pg_catalog;

CREATE TABLE accounts (
 login text PRIMARY KEY CHECK(login ~ '^[a-z0-9._-]{3,32}$'),
 name text NOT NULL CHECK(length(name) BETWEEN 1 AND 120),
 role text NOT NULL CHECK(role IN ('admin','teacher','student')),
 initial_admin boolean NOT NULL DEFAULT false CHECK(NOT initial_admin OR role='admin'),
 hash text NOT NULL,
 enabled boolean NOT NULL DEFAULT true,
 reset boolean NOT NULL DEFAULT true,
 failures int NOT NULL DEFAULT 0,
 locked timestamptz,
 version bigint NOT NULL DEFAULT 1
);
CREATE UNIQUE INDEX one_setup ON accounts(initial_admin) WHERE initial_admin;
CREATE TABLE groups(name text PRIMARY KEY, archived boolean NOT NULL DEFAULT false);
CREATE TABLE subjects(name text PRIMARY KEY);
CREATE TABLE students (
 code text PRIMARY KEY,
 login text UNIQUE NOT NULL REFERENCES accounts,
 grp text NOT NULL REFERENCES groups
);
CREATE TABLE memberships (
 code text REFERENCES students, grp text REFERENCES groups,
 since timestamptz DEFAULT clock_timestamp(), until_at timestamptz,
 PRIMARY KEY(code,since)
);
CREATE UNIQUE INDEX current_group ON memberships(code) WHERE until_at IS NULL;
CREATE TABLE courses (
 id int GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
 subject text NOT NULL REFERENCES subjects,
 grp text NOT NULL REFERENCES groups,
 year int NOT NULL CHECK(year BETWEEN 2000 AND 2100),
 term int NOT NULL CHECK(term BETWEEN 1 AND 12),
 control text NOT NULL CHECK(control IN ('exam','pass')),
 teacher text NOT NULL REFERENCES accounts,
 plan jsonb NOT NULL DEFAULT '{"pass":60,"good":70,"excellent":85,"works":[]}',
 lessons jsonb NOT NULL DEFAULT '[]',
 revision int NOT NULL DEFAULT 1,
 closed boolean NOT NULL DEFAULT false,
 UNIQUE(subject,grp,year,term)
);
CREATE TABLE enrollments (
 course int REFERENCES courses,
 code text REFERENCES students,
 active boolean NOT NULL DEFAULT true,
 scores jsonb NOT NULL DEFAULT '[]',
 attendance jsonb NOT NULL DEFAULT '[]',
 final int CHECK(final BETWEEN 2 AND 5),
 credit boolean,
 CHECK (final IS NULL OR credit IS NULL),
 PRIMARY KEY(course,code)
);
CREATE INDEX student_courses ON enrollments(code);
CREATE FUNCTION check_result() RETURNS trigger LANGUAGE plpgsql SET search_path=gf,pg_catalog AS $$
DECLARE kind text;
BEGIN
    SELECT control INTO STRICT kind FROM courses WHERE id=NEW.course;
    IF (kind='pass' AND NEW.final IS NOT NULL) OR (kind='exam' AND NEW.credit IS NOT NULL) THEN
        RAISE EXCEPTION 'Итог не соответствует форме контроля';
    END IF;
    RETURN NEW;
END $$;
CREATE TRIGGER result_type BEFORE INSERT OR UPDATE OF final,credit,course ON enrollments
FOR EACH ROW EXECUTE FUNCTION check_result();
CREATE TABLE audit (
 id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
 at_time timestamptz DEFAULT clock_timestamp(),
 actor text NOT NULL, action text NOT NULL, detail jsonb NOT NULL
);
GRANT SELECT, INSERT ON audit TO gf_app;
GRANT SELECT, INSERT, UPDATE ON accounts,groups,students,subjects,memberships,courses,enrollments TO gf_app;
CREATE FUNCTION who() RETURNS text LANGUAGE sql STABLE AS $$SELECT current_setting('gf.actor',true)$$;
CREATE FUNCTION is_admin() RETURNS boolean LANGUAGE sql STABLE AS $$SELECT current_setting('gf.role',true)='admin'$$;
CREATE FUNCTION teaches(int) RETURNS boolean LANGUAGE sql STABLE SECURITY DEFINER SET search_path=gf,pg_catalog AS $$
 SELECT EXISTS(SELECT 1 FROM courses WHERE id=$1 AND teacher=who() AND NOT closed)
$$;
CREATE FUNCTION enrolled(int) RETURNS boolean LANGUAGE sql STABLE SECURITY DEFINER SET search_path=gf,pg_catalog AS $$
 SELECT EXISTS(SELECT 1 FROM enrollments e JOIN students s USING(code) WHERE e.course=$1 AND s.login=who())
$$;
ALTER TABLE courses ENABLE ROW LEVEL SECURITY;
CREATE POLICY read_course ON courses FOR SELECT USING (is_admin() OR teacher=who() OR enrolled(id));
CREATE POLICY manage_course ON courses FOR ALL USING (is_admin() OR (teacher=who() AND NOT closed)) WITH CHECK (is_admin() OR teacher=who());
ALTER TABLE enrollments ENABLE ROW LEVEL SECURITY;
CREATE POLICY read_marks ON enrollments FOR SELECT USING(is_admin() OR teaches(course) OR code IN(SELECT code FROM students WHERE login=who()));
CREATE POLICY create_marks ON enrollments FOR INSERT WITH CHECK(is_admin());
CREATE POLICY update_marks ON enrollments FOR UPDATE USING(is_admin() OR (teaches(course) AND active));
ALTER TABLE audit ENABLE ROW LEVEL SECURITY;
CREATE POLICY admin_log ON audit FOR SELECT USING(is_admin());
CREATE POLICY append_log ON audit FOR INSERT WITH CHECK(actor=who());
ALTER TABLE students ENABLE ROW LEVEL SECURITY;
CREATE POLICY admin_student ON students FOR ALL USING(is_admin());
CREATE POLICY read_student ON students FOR SELECT USING(login=who() OR EXISTS(SELECT 1 FROM courses c WHERE c.grp=students.grp AND c.teacher=who() AND NOT c.closed));
ALTER TABLE memberships ENABLE ROW LEVEL SECURITY;
CREATE POLICY admin_history ON memberships FOR ALL USING(is_admin());
ALTER TABLE groups ENABLE ROW LEVEL SECURITY;
CREATE POLICY admin_group ON groups FOR ALL USING(is_admin());
ALTER TABLE subjects ENABLE ROW LEVEL SECURITY;
CREATE POLICY admin_subject ON subjects FOR ALL USING(is_admin());
COMMIT;
