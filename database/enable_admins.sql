BEGIN;
LOCK TABLE gf.accounts IN ACCESS EXCLUSIVE MODE;
ALTER TABLE gf.accounts ADD COLUMN IF NOT EXISTS initial_admin boolean NOT NULL DEFAULT false
    CHECK(NOT initial_admin OR role='admin');
UPDATE gf.accounts SET initial_admin=true
WHERE role='admin' AND NOT EXISTS (SELECT FROM gf.accounts WHERE initial_admin)
    AND (SELECT count(*) FROM gf.accounts WHERE role='admin')=1;
CREATE UNIQUE INDEX IF NOT EXISTS one_setup ON gf.accounts(initial_admin) WHERE initial_admin;
DROP INDEX IF EXISTS gf.one_admin;
COMMIT;
