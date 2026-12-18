INSERT INTO enrollments(course,code) SELECT $1,code FROM students WHERE grp=$2;
