SELECT revision FROM courses WHERE id=$1 AND NOT closed AND (is_admin() OR teacher=who()) FOR UPDATE;
