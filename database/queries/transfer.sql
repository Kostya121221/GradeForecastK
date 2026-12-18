UPDATE students SET grp=$2 WHERE code=$1 AND grp=$3 AND grp<>$2 RETURNING code;
