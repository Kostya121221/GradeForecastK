INSERT INTO accounts(login,name,hash,role,reset,initial_admin)
VALUES($1,$2,gf.crypt($3,gf.gen_salt('bf',11)),'admin',false,true);
