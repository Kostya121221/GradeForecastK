UPDATE courses SET closed=true,revision=revision+1 WHERE id=$1;
