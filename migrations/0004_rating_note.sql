-- Audium schema v4: the user's own star rating (1 to 5, NULL = not rated)
-- and personal note for a book. Stored with the per-book speed: like it,
-- they belong to the user, never to the files.

ALTER TABLE book_settings ADD COLUMN rating INTEGER CHECK (rating BETWEEN 1 AND 5);
ALTER TABLE book_settings ADD COLUMN note TEXT;
