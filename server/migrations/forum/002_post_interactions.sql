-- Справочная миграция для баз, созданных схемой v1.
-- В рабочем сервере те же операции выполняются автоматически в createSchema().
ALTER TABLE forum_topics ADD COLUMN accepted_post_id TEXT;
ALTER TABLE forum_posts ADD COLUMN like_count INTEGER NOT NULL DEFAULT 0;

CREATE TABLE IF NOT EXISTS forum_post_likes (
    post_id TEXT NOT NULL REFERENCES forum_posts(id) ON DELETE CASCADE,
    user_id TEXT NOT NULL REFERENCES forum_users(id) ON DELETE CASCADE,
    created_at TEXT NOT NULL,
    PRIMARY KEY(post_id, user_id)
);

CREATE INDEX IF NOT EXISTS idx_forum_post_likes_post
    ON forum_post_likes(post_id);

INSERT OR REPLACE INTO forum_meta(key, value) VALUES('schema_version', '2');
