UPDATE groups SET archived=true WHERE name=$1 AND NOT archived RETURNING name;
