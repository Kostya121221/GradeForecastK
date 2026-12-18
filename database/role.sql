\set ON_ERROR_STOP on
DO $$
DECLARE
    pass text := btrim(pg_read_file('/run/private/app-password'), E'\n');
BEGIN
    IF pass !~ '^[a-f0-9]{64}$' THEN
        RAISE EXCEPTION 'Некорректный пароль служебной роли';
    END IF;
    EXECUTE format('CREATE ROLE gf_app LOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOINHERIT NOBYPASSRLS PASSWORD %L', pass);
END
$$;
REVOKE ALL ON DATABASE gradeforecast FROM PUBLIC;
GRANT CONNECT ON DATABASE gradeforecast TO gf_app;
REVOKE CREATE ON SCHEMA public FROM PUBLIC;
ALTER ROLE gf_app SET search_path = gf,pg_catalog;
ALTER ROLE gf_app SET statement_timeout='8s';
ALTER ROLE gf_app SET idle_in_transaction_session_timeout='30s';
ALTER ROLE gf_app SET lock_timeout='3s';
ALTER ROLE gf_app SET log_parameter_max_length='0';
ALTER ROLE gf_app SET log_parameter_max_length_on_error='0';
