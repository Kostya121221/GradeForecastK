UPDATE accounts SET hash=gf.crypt($2,gf.gen_salt('bf',11)),reset=$3,version=version+1,failures=0,locked=NULL WHERE login=$1 RETURNING version;
