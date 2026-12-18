\set ON_ERROR_STOP on
\i /opt/gf/role.sql
\i /opt/gf/schema.sql
\! touch /var/lib/postgresql/data/gf-ready
