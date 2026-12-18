SELECT login FROM accounts WHERE login=$1 AND enabled AND role='teacher' FOR SHARE;
