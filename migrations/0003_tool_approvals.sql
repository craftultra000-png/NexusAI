CREATE TABLE IF NOT EXISTS tool_calls(
  id TEXT PRIMARY KEY, task_id TEXT, run_id TEXT, requester TEXT, tool TEXT NOT NULL, params TEXT, op_class TEXT,
  approval_id TEXT, status TEXT NOT NULL, result TEXT, error TEXT, started_at INTEGER, finished_at INTEGER);
CREATE INDEX IF NOT EXISTS idx_toolcalls_task ON tool_calls(task_id, started_at);
CREATE TABLE IF NOT EXISTS tool_approvals(
  id TEXT PRIMARY KEY, task_id TEXT, tool_call_id TEXT, summary TEXT NOT NULL, status TEXT NOT NULL,
  created_at INTEGER NOT NULL, decided_at INTEGER);
CREATE INDEX IF NOT EXISTS idx_approvals_status ON tool_approvals(status);
