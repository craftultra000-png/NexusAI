#!/bin/sh
# Creates the runtime folders and copies the example configuration files (never overwrites yours).
set -e
cd "$(dirname "$0")/.."
for f in config/app config/providers config/policies/tools-policy config/policies/research-policy; do
  if [ ! -f "$f.json" ] && [ -f "$f.example.json" ]; then cp "$f.example.json" "$f.json"; echo "created $f.json"; fi
done
mkdir -p data/database data/workspace/tasks data/workspace/user_files data/secrets data/backups logs
chmod 700 data/secrets
echo "environment ready. Next: sh ./scripts/build.sh then sh ./scripts/run.sh"
