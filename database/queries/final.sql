UPDATE enrollments e SET final=NULLIF($3,'')::integer
FROM courses c WHERE c.id=e.course AND c.control='exam'
AND e.course=$1 AND e.code=$2 AND e.active RETURNING e.code;
