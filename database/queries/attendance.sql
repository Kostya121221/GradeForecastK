UPDATE enrollments SET attendance=$3::jsonb WHERE course=$1 AND code=$2 AND active AND final IS NULL AND credit IS NULL RETURNING code;
