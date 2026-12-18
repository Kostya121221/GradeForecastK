UPDATE accounts SET enabled=$2,version=version+1 WHERE login=$1;
