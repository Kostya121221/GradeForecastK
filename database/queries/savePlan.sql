WITH reset_empty AS (
    UPDATE enrollments SET scores='[]'::jsonb
    WHERE course=$1 AND active AND scores<>'[]'::jsonb
      AND scores <@ '[{"state":"pending","points":null}]'::jsonb
)
UPDATE courses SET plan=$2::jsonb WHERE id=$1;
