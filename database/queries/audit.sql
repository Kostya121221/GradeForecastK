INSERT INTO audit(actor,action,detail) VALUES(who(),$1,$2::jsonb);
