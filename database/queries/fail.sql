UPDATE accounts SET failures=CASE WHEN failures>=4 THEN 0 ELSE failures+1 END,locked=CASE WHEN failures>=4 THEN now()+interval '15 minutes' END WHERE login=$1;
