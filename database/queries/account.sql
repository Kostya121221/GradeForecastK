SELECT jsonb_build_object('role',role,'version',version::text,'enabled',enabled,'reset',reset,'locked',coalesce(locked>now(),false),'name',name) FROM accounts WHERE login=$1 FOR UPDATE;
