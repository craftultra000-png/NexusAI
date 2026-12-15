CREATE TABLE IF NOT EXISTS conversations(
  id TEXT PRIMARY KEY, title TEXT NOT NULL, settings TEXT, created_at INTEGER NOT NULL, updated_at INTEGER NOT NULL);
CREATE TABLE IF NOT EXISTS messages(
  id TEXT PRIMARY KEY, conversation_id TEXT NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,
  role TEXT NOT NULL, author TEXT, content TEXT NOT NULL, task_id TEXT, meta TEXT, created_at INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS idx_messages_conv ON messages(conversation_id, created_at);
CREATE TABLE IF NOT EXISTS tasks(
  id TEXT PRIMARY KEY, conversation_id TEXT NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,
  type TEXT NOT NULL, status TEXT NOT NULL, stage TEXT, prompt TEXT NOT NULL, config TEXT, plan TEXT, report TEXT,
  error TEXT, outcome TEXT, created_at INTEGER NOT NULL, started_at INTEGER, finished_at INTEGER);
CREATE INDEX IF NOT EXISTS idx_tasks_conv ON tasks(conversation_id, created_at);
CREATE INDEX IF NOT EXISTS idx_tasks_status ON tasks(status);
CREATE TABLE IF NOT EXISTS task_events(
  seq INTEGER PRIMARY KEY AUTOINCREMENT, task_id TEXT, conversation_id TEXT, type TEXT NOT NULL,
  payload TEXT NOT NULL, created_at INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS idx_events_task ON task_events(task_id, seq);
CREATE TABLE IF NOT EXISTS model_runs(
  id TEXT PRIMARY KEY, task_id TEXT NOT NULL REFERENCES tasks(id) ON DELETE CASCADE, model_ref TEXT NOT NULL,
  provider TEXT NOT NULL, model TEXT NOT NULL, stage TEXT NOT NULL, round INTEGER NOT NULL DEFAULT 0, status TEXT NOT NULL,
  request TEXT, response TEXT, error TEXT, prompt_tokens INTEGER DEFAULT 0, completion_tokens INTEGER DEFAULT 0,
  meta TEXT, started_at INTEGER, finished_at INTEGER);
CREATE INDEX IF NOT EXISTS idx_runs_task ON model_runs(task_id, stage, round);
CREATE TABLE IF NOT EXISTS discussion_rounds(
  id TEXT PRIMARY KEY, task_id TEXT NOT NULL REFERENCES tasks(id) ON DELETE CASCADE, round_no INTEGER NOT NULL,
  status TEXT NOT NULL, summary TEXT, started_at INTEGER, finished_at INTEGER, UNIQUE(task_id, round_no));
CREATE TABLE IF NOT EXISTS position_revisions(
  id TEXT PRIMARY KEY, task_id TEXT NOT NULL REFERENCES tasks(id) ON DELETE CASCADE, model_ref TEXT NOT NULL,
  initial_run_id TEXT, revised_run_id TEXT, changed INTEGER, reason TEXT, changes TEXT, remaining_objections TEXT,
  confidence REAL, initial_label TEXT, revised_label TEXT, created_at INTEGER NOT NULL, UNIQUE(task_id, model_ref));
CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT NOT NULL);
