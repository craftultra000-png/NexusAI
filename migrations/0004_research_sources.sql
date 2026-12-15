CREATE TABLE IF NOT EXISTS sources(
  id TEXT PRIMARY KEY, task_id TEXT NOT NULL REFERENCES tasks(id) ON DELETE CASCADE, ord INTEGER NOT NULL DEFAULT 0,
  url TEXT NOT NULL, title TEXT, publisher TEXT, published_at TEXT, accessed_at INTEGER NOT NULL, snippet TEXT, query TEXT,
  UNIQUE(task_id, url));
CREATE TABLE IF NOT EXISTS run_sources(
  run_id TEXT NOT NULL REFERENCES model_runs(id) ON DELETE CASCADE, source_id TEXT NOT NULL REFERENCES sources(id) ON DELETE CASCADE,
  PRIMARY KEY(run_id, source_id));
