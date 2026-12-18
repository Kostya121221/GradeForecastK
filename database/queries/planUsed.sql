SELECT 1 FROM enrollments e
WHERE e.course=$1 AND (
    e.final IS NOT NULL OR e.credit IS NOT NULL OR EXISTS (
        SELECT 1 FROM jsonb_array_elements(e.scores) AS s
        WHERE s.value <> '{"state":"pending","points":null}'::jsonb
    )
)
LIMIT 1;
