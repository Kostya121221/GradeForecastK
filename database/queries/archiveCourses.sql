UPDATE courses SET closed=true,revision=revision+1 WHERE grp=$1 AND NOT closed;
