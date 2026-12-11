PRAGMA foreign_keys = ON;
PRAGMA journal_mode = WAL;
PRAGMA synchronous = NORMAL;
PRAGMA busy_timeout = 5000;

CREATE TABLE IF NOT EXISTS forum_meta (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS forum_categories (
    id TEXT PRIMARY KEY,
    slug TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    icon_key TEXT NOT NULL,
    accent_color TEXT NOT NULL,
    sort_order INTEGER NOT NULL DEFAULT 0,
    is_active INTEGER NOT NULL DEFAULT 1
);

CREATE TABLE IF NOT EXISTS forum_users (
    id TEXT PRIMARY KEY,
    display_name TEXT NOT NULL,
    avatar_color TEXT NOT NULL,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS forum_user_avatars (
    user_id TEXT PRIMARY KEY REFERENCES forum_users(id) ON DELETE CASCADE,
    avatar_url TEXT NOT NULL DEFAULT '',
    storage_key TEXT NOT NULL DEFAULT '',
    mime_type TEXT NOT NULL DEFAULT '',
    byte_size INTEGER NOT NULL DEFAULT 0,
    updated_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS forum_topics (
    id TEXT PRIMARY KEY,
    category_id TEXT NOT NULL REFERENCES forum_categories(id),
    author_id TEXT NOT NULL REFERENCES forum_users(id),
    title TEXT NOT NULL,
    preview TEXT NOT NULL,
    search_text TEXT NOT NULL,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    last_post_at TEXT NOT NULL,
    reply_count INTEGER NOT NULL DEFAULT 0,
    view_count INTEGER NOT NULL DEFAULT 0,
    popularity_score REAL NOT NULL DEFAULT 0,
    featured_order INTEGER NOT NULL DEFAULT 0,
    latest_sidebar_order INTEGER NOT NULL DEFAULT 0,
    status TEXT NOT NULL DEFAULT 'open',
    revision INTEGER NOT NULL DEFAULT 1,
    accepted_post_id TEXT,
    deleted_at TEXT
);

CREATE TABLE IF NOT EXISTS forum_posts (
    id TEXT PRIMARY KEY,
    topic_id TEXT NOT NULL REFERENCES forum_topics(id) ON DELETE CASCADE,
    author_id TEXT NOT NULL REFERENCES forum_users(id),
    reply_to_id TEXT REFERENCES forum_posts(id),
    position INTEGER NOT NULL,
    body TEXT NOT NULL,
    search_text TEXT NOT NULL,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    revision INTEGER NOT NULL DEFAULT 1,
    like_count INTEGER NOT NULL DEFAULT 0,
    deleted_at TEXT
);

CREATE TABLE IF NOT EXISTS forum_post_likes (
    post_id TEXT NOT NULL REFERENCES forum_posts(id) ON DELETE CASCADE,
    user_id TEXT NOT NULL REFERENCES forum_users(id) ON DELETE CASCADE,
    created_at TEXT NOT NULL,
    PRIMARY KEY(post_id, user_id)
);

CREATE TABLE IF NOT EXISTS forum_tags (
    id TEXT PRIMARY KEY,
    slug TEXT NOT NULL UNIQUE,
    name TEXT NOT NULL,
    display_order INTEGER NOT NULL DEFAULT 100
);

CREATE TABLE IF NOT EXISTS forum_topic_tags (
    topic_id TEXT NOT NULL REFERENCES forum_topics(id) ON DELETE CASCADE,
    tag_id TEXT NOT NULL REFERENCES forum_tags(id) ON DELETE CASCADE,
    PRIMARY KEY(topic_id, tag_id)
);

CREATE TABLE IF NOT EXISTS forum_subscriptions (
    user_id TEXT NOT NULL,
    topic_id TEXT NOT NULL REFERENCES forum_topics(id) ON DELETE CASCADE,
    created_at TEXT NOT NULL,
    PRIMARY KEY(user_id, topic_id)
);

CREATE TABLE IF NOT EXISTS forum_read_state (
    user_id TEXT NOT NULL,
    topic_id TEXT NOT NULL REFERENCES forum_topics(id) ON DELETE CASCADE,
    last_read_post_id TEXT,
    last_read_at TEXT NOT NULL,
    PRIMARY KEY(user_id, topic_id)
);

CREATE TABLE IF NOT EXISTS forum_change_log (
    sequence INTEGER PRIMARY KEY AUTOINCREMENT,
    entity_type TEXT NOT NULL,
    entity_id TEXT NOT NULL,
    operation TEXT NOT NULL,
    changed_at TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS forum_idempotency (
    request_id TEXT PRIMARY KEY,
    response_json TEXT NOT NULL,
    created_at TEXT NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_forum_topics_activity
    ON forum_topics(last_post_at DESC, id DESC);
CREATE INDEX IF NOT EXISTS idx_forum_topics_category
    ON forum_topics(category_id, last_post_at DESC);
CREATE INDEX IF NOT EXISTS idx_forum_topics_search
    ON forum_topics(search_text);
CREATE INDEX IF NOT EXISTS idx_forum_posts_topic
    ON forum_posts(topic_id, position);
CREATE INDEX IF NOT EXISTS idx_forum_posts_created
    ON forum_posts(created_at DESC);
CREATE INDEX IF NOT EXISTS idx_forum_posts_search
    ON forum_posts(search_text);
CREATE INDEX IF NOT EXISTS idx_forum_post_likes_post
    ON forum_post_likes(post_id);
CREATE INDEX IF NOT EXISTS idx_forum_changes_sequence
    ON forum_change_log(sequence);

INSERT OR REPLACE INTO forum_meta(key, value) VALUES('schema_version', '3');
