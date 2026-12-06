#!/usr/bin/env bash
# One-shot verified migration: Neon PostgreSQL -> Oracle Cloud Always Free TimescaleDB (10 TB/mo egress)
# Usage:
#   export NEON_URL="postgres://...@...neon.tech/neondb?sslmode=require"
#   export OCI_URL="postgres://sonometri:<PASS>@127.0.0.1:5432/sonometri"
#   bash migrate-from-neon.sh

set -euo pipefail

: "${NEON_URL:?Set NEON_URL to your source Neon connection string}"
: "${OCI_URL:?Set OCI_URL to your target OCI PostgreSQL/TimescaleDB connection string}"

DUMP_FILE="sonometri_neon_$(date +%Y%m%d_%H%M%S).sql"

echo "[1/4] Dumping data-only from Neon (preserving hypertable schema on OCI)..."
pg_dump "$NEON_URL" \
  --data-only \
  --no-owner \
  --no-privileges \
  --table=suara_readings \
  --table=suara_wifi_anchors \
  -f "$DUMP_FILE"

echo "[2/4] Restoring into OCI TimescaleDB..."
psql "$OCI_URL" -v ON_ERROR_STOP=1 -f "$DUMP_FILE"

echo "[3/4] Syncing BIGSERIAL sequence & refreshing continuous aggregates..."
psql "$OCI_URL" -v ON_ERROR_STOP=1 <<'SQL'
SELECT setval(
  pg_get_serial_sequence('suara_readings', 'id'),
  COALESCE((SELECT MAX(id) FROM suara_readings), 1),
  true
);
CALL refresh_continuous_aggregate('sonometri_1m', NULL, NOW());
CALL refresh_continuous_aggregate('sonometri_1h', NULL, NOW());
SQL

echo "[4/4] Verifying row count and latest timestamp parity..."
echo "--- NEON ---"
psql "$NEON_URL" -c "SELECT COUNT(*) AS rows, MIN(recorded_at) AS first_ts, MAX(recorded_at) AS last_ts FROM suara_readings;"
echo "--- OCI TIMESCALEDB ---"
psql "$OCI_URL" -c "SELECT COUNT(*) AS rows, MIN(recorded_at) AS first_ts, MAX(recorded_at) AS last_ts FROM suara_readings;"

echo "DONE! Update Vercel Environment Variables:"
echo "  DATABASE_URL=postgres://sonometri:<PASS>@<OCI_STATIC_IP>:6432/sonometri?sslmode=require"
echo "  STORAGE_LIMIT_MB=20480"
