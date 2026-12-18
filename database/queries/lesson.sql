UPDATE courses SET lessons=lessons || jsonb_build_array($2::jsonb) WHERE id=$1;
