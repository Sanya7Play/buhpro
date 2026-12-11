PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS forum_user_avatars (
    user_id TEXT PRIMARY KEY REFERENCES forum_users(id) ON DELETE CASCADE,
    avatar_url TEXT NOT NULL DEFAULT '',
    storage_key TEXT NOT NULL DEFAULT '',
    mime_type TEXT NOT NULL DEFAULT '',
    byte_size INTEGER NOT NULL DEFAULT 0,
    updated_at TEXT NOT NULL
);

INSERT INTO forum_categories(id, slug, name, icon_key, accent_color, sort_order, is_active)
VALUES
    ('labor-law', 'labor-law', 'Трудовое право', 'briefcase', '#8266C9', 1, 1),
    ('taxes', 'taxes', 'Налоги', 'calculator', '#C28A3B', 2, 1),
    ('contracts', 'contracts', 'Договоры', 'document', '#4E82C2', 3, 1),
    ('dismissal', 'dismissal', 'Увольнение', 'user-remove', '#C86678', 4, 1),
    ('inspections', 'inspections', 'Проверки', 'search-document', '#7568B3', 5, 1),
    ('documents', 'documents', 'Документы', 'clipboard', '#2998CF', 6, 1),
    ('salary-payments', 'salary-payments', 'Зарплата и выплаты', 'wallet', '#D17942', 7, 1),
    ('leave-sick', 'leave-sick', 'Отпуска и больничные', 'calendar', '#5A8ED0', 8, 1),
    ('working-time', 'working-time', 'Рабочее время', 'clock', '#B36A9D', 9, 1),
    ('work-safety', 'work-safety', 'Охрана труда', 'shield', '#6E74C5', 10, 1),
    ('labor-disputes', 'labor-disputes', 'Трудовые споры', 'scales', '#A36B4D', 11, 1),
    ('social-benefits', 'social-benefits', 'Социальные гарантии', 'heart', '#C65A8B', 12, 1)
ON CONFLICT(id) DO UPDATE SET
    slug = excluded.slug,
    name = excluded.name,
    icon_key = excluded.icon_key,
    accent_color = excluded.accent_color,
    sort_order = excluded.sort_order,
    is_active = 1;

INSERT OR REPLACE INTO forum_meta(key, value) VALUES('schema_version', '3');
