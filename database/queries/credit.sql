UPDATE enrollments e SET credit=NULLIF($3,'')::boolean
FROM courses c WHERE c.id=e.course AND c.control='pass'
AND e.course=$1 AND e.code=$2 AND e.active RETURNING e.code;
