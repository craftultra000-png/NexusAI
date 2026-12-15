CREATE TABLE IF NOT EXISTS providers(
  name TEXT PRIMARY KEY, type TEXT NOT NULL, base_url TEXT NOT NULL, enabled INTEGER NOT NULL DEFAULT 1, config TEXT);
CREATE TABLE IF NOT EXISTS models(
  id TEXT PRIMARY KEY, provider TEXT NOT NULL, model TEXT NOT NULL, display_name TEXT, enabled INTEGER NOT NULL DEFAULT 1,
  capabilities TEXT, added_at INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS idx_models_provider ON models(provider);
