SELECT count(*)
FROM courses c JOIN enrollments e ON e.course=c.id
WHERE NOT c.closed AND e.active AND e.final IS NULL AND e.credit IS NULL
  AND (c.id=$1 OR ($1=0 AND c.grp=$2));
