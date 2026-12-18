WITH old AS (UPDATE enrollments e SET active=false FROM courses c WHERE c.id=e.course AND NOT c.closed AND e.code=$1 AND e.active RETURNING e.course)
UPDATE courses SET revision=revision+1 WHERE id IN (SELECT course FROM old);
