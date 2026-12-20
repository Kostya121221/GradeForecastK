INSERT INTO accounts(login,name,hash,role,reset)
SELECT $1,$2,gf.crypt($3,gf.gen_salt('bf',11)),$4,true
WHERE gf.is_admin()
RETURNING login;
