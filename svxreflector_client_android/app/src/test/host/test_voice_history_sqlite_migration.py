#!/usr/bin/env python3
"""Host regression for the production SQLite schema/migration SQL (not Android APIs)."""
import pathlib
import re
import sqlite3

root = pathlib.Path(__file__).resolve().parents[4]
source = (root / "app/src/main/java/fi/svxlink/client/VoiceHistoryStore.java").read_text()
create_table = re.search(r'db\.execSQL\("(CREATE TABLE turns\([^\"]+)"\);', source)
create_index = re.search(r'db\.execSQL\("(CREATE INDEX(?: IF NOT EXISTS)? turns_timestamp_id[^\"]+)"\);', source)
upgrade_index = re.search(r'if \(oldVersion < 2\) db\.execSQL\("(CREATE INDEX IF NOT EXISTS turns_timestamp_id[^\"]+)"\);', source)
assert create_table and create_index and upgrade_index, "production schema SQL not found"

# Model an existing v1 database: use the production table declaration, keep an old row,
# then execute the exact SQL string used by onUpgrade(v1, v2).
db = sqlite3.connect(":memory:")
db.execute(create_table.group(1))
db.execute("INSERT INTO turns VALUES(?,?,?,?,?,?,?,?,?)", (
    "old-id", "CALL", "endpoint", "old-id.opus", "RX", 100, 1000, 500, 0))
db.execute(upgrade_index.group(1))
row = db.execute("SELECT id FROM turns ORDER BY timestamp ASC,id ASC LIMIT 1").fetchone()
assert row == ("old-id",), "v1 row was not retained / query order changed"
plan = " ".join(str(part) for row in db.execute(
    "EXPLAIN QUERY PLAN SELECT id,path FROM turns ORDER BY timestamp ASC,id ASC LIMIT 1") for part in row)
assert "turns_timestamp_id" in plan, f"ordering query did not use the migrated index: {plan}"

# Fresh installations use the production onCreate index statement too.
fresh = sqlite3.connect(":memory:")
fresh.execute(create_table.group(1))
fresh.execute(create_index.group(1))
indexes = {row[1] for row in fresh.execute("PRAGMA index_list(turns)")}
assert "turns_timestamp_id" in indexes, f"onCreate index missing: {indexes}"
print("test_voice_history_sqlite_migration: PASS (v1 row retained; migrated and fresh query plans indexed)")
