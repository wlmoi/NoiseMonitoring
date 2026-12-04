-- SUARA V7 7-Day Noise Monitoring Schema (Supabase / Neon / PostgreSQL Free Tier)
-- 7 days @ 1-minute interval = 10,080 rows (~2.5 MB including indexes = 0.5% of 500 MB free tier)

CREATE TABLE IF NOT EXISTS suara_readings (
  id           BIGSERIAL PRIMARY KEY,
  device_id    TEXT NOT NULL DEFAULT 'suara-esp32s3-01',
  seq          BIGINT NOT NULL DEFAULT 0,
  recorded_at  TIMESTAMPTZ NOT NULL DEFAULT NOW(),
  laeq_db      REAL NOT NULL,
  lceq_db      REAL,
  lzeq_db      REAL,
  laf_max_db   REAL,
  lc_peak_db   REAL,
  l10_db       REAL,
  l50_db       REAL,
  l90_db       REAL,
  dom_hz       REAL,
  oct31        JSONB,
  fft96        JSONB,
  wave64       JSONB,
  sram_free    INTEGER,
  psram_free   INTEGER,
  rssi         INTEGER,
  oled_ok      BOOLEAN DEFAULT FALSE,
  source_mode  TEXT DEFAULT 'cloud_push',
  client_ip    TEXT,
  geo_lat      REAL,
  geo_lon      REAL,
  geo_city     TEXT,
  geo_region   TEXT,
  geo_country  TEXT
);

CREATE INDEX IF NOT EXISTS idx_suara_device_time
  ON suara_readings (device_id, recorded_at DESC);

-- Optional unique constraint for idempotent LittleFS backfill
CREATE UNIQUE INDEX IF NOT EXISTS idx_suara_device_seq_ts
  ON suara_readings (device_id, seq, recorded_at);
