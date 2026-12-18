SELECT hash = gf.crypt($2, hash) FROM accounts WHERE login=$1;
