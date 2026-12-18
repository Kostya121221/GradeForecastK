SELECT name FROM groups WHERE name=$1 AND NOT archived FOR SHARE;
