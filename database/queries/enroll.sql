WITH added AS (INSERT INTO enrollments(course,code) SELECT id,$1 FROM courses WHERE grp=$2 AND NOT closed
ON CONFLICT(course,code) DO UPDATE SET active=true RETURNING course)
UPDATE courses SET revision=revision+1 WHERE id IN (SELECT course FROM added);
