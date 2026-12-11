CREATE TABLE IF NOT EXISTS auth_subscriptions (
    user_id TEXT PRIMARY KEY REFERENCES auth_accounts(user_id) ON DELETE CASCADE,
    status TEXT NOT NULL CHECK(status IN ('active', 'trialing', 'revoked')),
    starts_at INTEGER NOT NULL CHECK(typeof(starts_at) = 'integer' AND starts_at >= 0),
    expires_at INTEGER NOT NULL CHECK(typeof(expires_at) = 'integer' AND expires_at > starts_at AND expires_at <= 253402300799),
    updated_at INTEGER NOT NULL CHECK(typeof(updated_at) = 'integer')
);

CREATE TABLE IF NOT EXISTS auth_subscription_events (
    event_id TEXT PRIMARY KEY,
    user_id TEXT NOT NULL REFERENCES auth_accounts(user_id) ON DELETE CASCADE,
    action TEXT NOT NULL CHECK(action IN ('grant', 'revoke')),
    payload TEXT NOT NULL,
    created_at INTEGER NOT NULL
);
