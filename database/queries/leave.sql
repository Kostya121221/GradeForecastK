UPDATE memberships SET until_at=clock_timestamp() WHERE code=$1 AND until_at IS NULL;
