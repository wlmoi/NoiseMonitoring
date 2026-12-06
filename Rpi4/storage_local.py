#!/usr/bin/env python3
"""
SONOMETRI V7 (RPi4) — 62-Day Local Offline SQLite WAL Storage + Deduplicated Cloud Backfill
Stores 1-minute rolling records (up to 62 days = 89,280 rows) and unsynced backlog locally
so zero data is lost if Wi-Fi/internet goes offline.
"""

import json
import os
import sqlite3
import time
from typing import Dict, List, Any


class LocalStorage62Day:
    RETENTION_DAYS = 62

    def __init__(self, db_path: str):
        os.makedirs(os.path.dirname(os.path.abspath(db_path)), exist_ok=True)
        self.db_path = db_path
        self.conn = sqlite3.connect(db_path, check_same_thread=False)
        self.conn.execute("PRAGMA journal_mode=WAL;")
        self.conn.execute("PRAGMA synchronous=NORMAL;")
        self.conn.execute("""
            CREATE TABLE IF NOT EXISTS local_readings (
                seq         INTEGER PRIMARY KEY AUTOINCREMENT,
                ts_ms       INTEGER NOT NULL,
                recorded_at TEXT NOT NULL,
                payload     TEXT NOT NULL,
                synced      INTEGER NOT NULL DEFAULT 0
            )
        """)
        self.conn.execute("CREATE INDEX IF NOT EXISTS idx_local_synced ON local_readings (synced, seq ASC)")
        self.conn.execute("CREATE INDEX IF NOT EXISTS idx_local_ts ON local_readings (ts_ms ASC)")
        self.conn.commit()
        self._last_prune = 0.0

    def next_seq(self) -> int:
        row = self.conn.execute("SELECT COALESCE(MAX(seq), 0) FROM local_readings").fetchone()
        return int(row[0]) + 1

    def append(self, payload: Dict[str, Any], synced: bool = False) -> int:
        ts_ms = int(payload.get("ts_ms") or time.time() * 1000)
        rec_at = str(payload.get("recorded_at") or time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(ts_ms / 1000.0)))
        cur = self.conn.execute(
            "INSERT INTO local_readings (ts_ms, recorded_at, payload, synced) VALUES (?, ?, ?, ?)",
            (ts_ms, rec_at, json.dumps(payload, separators=(",", ":")), 1 if synced else 0),
        )
        self.conn.commit()
        self._prune_old_if_needed()
        return int(cur.lastrowid)

    def mark_synced(self, seqs: List[int]) -> None:
        if not seqs:
            return
        placeholders = ",".join("?" for _ in seqs)
        self.conn.execute(f"UPDATE local_readings SET synced = 1 WHERE seq IN ({placeholders})", seqs)
        self.conn.commit()

    def get_unsynced_batch(self, limit: int = 20) -> List[Dict[str, Any]]:
        rows = self.conn.execute(
            "SELECT seq, payload FROM local_readings WHERE synced = 0 ORDER BY seq ASC LIMIT ?",
            (limit,),
        ).fetchall()
        out = []
        for seq, raw in rows:
            try:
                p = json.loads(raw)
                p["seq"] = int(seq)
                out.append(p)
            except Exception:
                continue
        return out

    def stats(self) -> Dict[str, Any]:
        row = self.conn.execute(
            "SELECT COUNT(*), SUM(CASE WHEN synced=1 THEN 1 ELSE 0 END), COALESCE(MAX(seq),0) FROM local_readings"
        ).fetchone()
        total = int(row[0] or 0)
        synced = int(row[1] or 0)
        last_seq = int(row[2] or 0)
        size_b = os.path.getsize(self.db_path) if os.path.exists(self.db_path) else 0
        return {
            "records": total,
            "synced": synced,
            "pending": max(0, total - synced),
            "last_seq": last_seq,
            "size_bytes": size_b,
            "retention_days": self.RETENTION_DAYS,
        }

    def _prune_old_if_needed(self) -> None:
        now = time.time()
        if now - self._last_prune < 3600:
            return
        self._last_prune = now
        cutoff_ms = int((now - self.RETENTION_DAYS * 86400) * 1000)
        self.conn.execute("DELETE FROM local_readings WHERE ts_ms < ? AND synced = 1", (cutoff_ms,))
        self.conn.commit()
