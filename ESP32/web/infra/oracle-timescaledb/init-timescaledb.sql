-- SONOMETRI V7 High-Egress TimescaleDB Schema (PostgreSQL 16 + TimescaleDB)
-- Drop-in compatible with ESP32/web/lib/store.js (zero SQL rewrite required)

CREATE EXTENSION IF NOT EXISTS timescaledb;
CREATE EXTENSION IF NOT EXISTS pg_stat_statements;

CREATE TABLE IF NOT EXISTS suara_readings (
  id             BIGSERIAL,
  device_id      TEXT NOT NULL DEFAULT 'sonometri-esp32s3-01',
  seq            BIGINT NOT NULL DEFAULT 0,
  recorded_at    TIMESTAMPTZ NOT NULL DEFAULT NOW(),
  laeq_db        REAL NOT NULL,
  lceq_db        REAL,
  lzeq_db        REAL,
  laf_max_db     REAL,
  lc_peak_db     REAL,
  l10_db         REAL,
  l50_db         REAL,
  l90_db         REAL,
  dom_hz         REAL,
  oct31          JSONB,
  fft96          JSONB,
  wave64         JSONB,
  sram_free      INTEGER,
  psram_free     INTEGER,
  rssi           INTEGER,
  oled_ok        BOOLEAN DEFAULT FALSE,
  source_mode    TEXT DEFAULT '1_esp32s3',
  client_ip      TEXT,
  geo_lat        REAL,
  geo_lon        REAL,
  geo_city       TEXT,
  geo_region     TEXT,
  geo_country    TEXT,
  geo_source     TEXT,
  geo_accuracy_m REAL,
  PRIMARY KEY (recorded_at, id)
);

-- Convert to TimescaleDB Hypertable (7-day chunks for fast 24h / 7d / 31d / 62d scans)
SELECT create_hypertable(
  'suara_readings',
  by_range('recorded_at', INTERVAL '7 days'),
  if_not_exists => TRUE
);

-- Fast covering & partial indexes for 1-row live / spectrum / location queries
CREATE INDEX IF NOT EXISTS idx_suara_device_time
  ON suara_readings (device_id, recorded_at DESC);

CREATE INDEX IF NOT EXISTS idx_suara_recorded_at
  ON suara_readings (recorded_at DESC);

CREATE INDEX IF NOT EXISTS idx_suara_geo_latest
  ON suara_readings (recorded_at DESC)
  WHERE geo_lat IS NOT NULL;

CREATE INDEX IF NOT EXISTS idx_suara_spec_latest
  ON suara_readings (recorded_at DESC)
  WHERE oct31 IS NOT NULL;

-- Automatic TimescaleDB columnar compression after 7 days (~85-92% disk savings!)
ALTER TABLE suara_readings SET (
  timescaledb.compress,
  timescaledb.compress_segmentby = 'device_id',
  timescaledb.compress_orderby = 'recorded_at DESC'
);

SELECT add_compression_policy('suara_readings', INTERVAL '7 days', if_not_exists => TRUE);

-- Continuous Aggregate 1: 1-minute energy-averaged rollups (instant 24h / 7d charts)
CREATE MATERIALIZED VIEW IF NOT EXISTS sonometri_1m
WITH (timescaledb.continuous) AS
SELECT
  time_bucket('1 minute', recorded_at) AS bucket,
  device_id,
  COUNT(*) AS samples,
  10.0 * LOG(AVG(POWER(10.0, laeq_db / 10.0))) AS laeq_db,
  10.0 * LOG(AVG(POWER(10.0, COALESCE(lceq_db, laeq_db) / 10.0))) AS lceq_db,
  10.0 * LOG(AVG(POWER(10.0, COALESCE(lzeq_db, laeq_db) / 10.0))) AS lzeq_db,
  MIN(laeq_db) AS min_laeq,
  MAX(laeq_db) AS max_laeq,
  AVG(dom_hz) AS dom_hz
FROM suara_readings
WHERE laeq_db > 0
GROUP BY bucket, device_id
WITH NO DATA;

SELECT add_continuous_aggregate_policy(
  'sonometri_1m',
  start_offset => INTERVAL '3 hours',
  end_offset   => INTERVAL '1 minute',
  schedule_interval => INTERVAL '1 minute',
  if_not_exists => TRUE
);

-- Continuous Aggregate 2: 1-hour energy-averaged rollups (instant 31d / 62d / 1y diurnal profiles)
CREATE MATERIALIZED VIEW IF NOT EXISTS sonometri_1h
WITH (timescaledb.continuous) AS
SELECT
  time_bucket('1 hour', recorded_at) AS bucket,
  device_id,
  COUNT(*) AS samples,
  10.0 * LOG(AVG(POWER(10.0, laeq_db / 10.0))) AS laeq_db,
  MIN(laeq_db) AS min_laeq,
  MAX(laeq_db) AS max_laeq
FROM suara_readings
WHERE laeq_db > 0
GROUP BY bucket, device_id
WITH NO DATA;

SELECT add_continuous_aggregate_policy(
  'sonometri_1h',
  start_offset => INTERVAL '3 days',
  end_offset   => INTERVAL '1 hour',
  schedule_interval => INTERVAL '15 minutes',
  if_not_exists => TRUE
);

-- Self-learning GPS + BSSID Wi-Fi anchors table (Tier 1 location resolver)
CREATE TABLE IF NOT EXISTS suara_wifi_anchors (
  bssid      TEXT PRIMARY KEY,
  device_id  TEXT NOT NULL DEFAULT 'sonometri-esp32s3-01',
  ssid       TEXT,
  lat        REAL NOT NULL,
  lon        REAL NOT NULL,
  accuracy_m REAL DEFAULT 10,
  address    TEXT,
  city       TEXT,
  source     TEXT DEFAULT 'Kalibrasi GPS HP dan BSSID',
  updated_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
