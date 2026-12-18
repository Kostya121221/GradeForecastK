WITH revoked AS (
    UPDATE accounts SET version=version+1
    WHERE login=(SELECT teacher FROM courses WHERE id=$1) AND login<>$2
    RETURNING login
)
UPDATE courses SET teacher=$2,revision=revision+1 WHERE id=$1 RETURNING (SELECT login FROM revoked);
