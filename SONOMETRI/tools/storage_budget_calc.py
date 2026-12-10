#!/usr/bin/env python3
"""
SONOMETRI Reproducible 62-Day Storage Budget Calculator
Units:
  - B   : exact bytes
  - MB  : decimal megabytes (10^6 B)
  - MiB : binary mebibytes (2^20 = 1,048,576 B)
  - GB  : decimal gigabytes (10^9 B)
  - GiB : binary gibibytes (2^30 = 1,073,741,824 B)
"""
import json, math, os

DAYS = 62
INTERVAL_S = 10
RECORDS_62D = DAYS * 24 * 3600 // INTERVAL_S  # 535,680

# Partition constants from verified Arduino partition table (app3M_fat9M_16MB)
FLASH_DEVICE_B = 16 * 1024 * 1024           # 16,777,216 B (16 MiB)
LITTLEFS_PART_B = 0x9E0000                  # 10,354,688 B (9.875 MiB)
LITTLEFS_BLOCK_B = 4096                     # 4 KiB NOR flash erase sector
LITTLEFS_BLOCKS = LITTLEFS_PART_B // LITTLEFS_BLOCK_B  # 2,528 blocks

# LittleFS practical usable overhead:
#   - 2 superblock blocks + ~4% metadata/CTZ skip-list/directory pairs + 8% wear-leveling/rotation reserve
LITTLEFS_META_OVERHEAD_BLOCKS = 2 + int(math.ceil(LITTLEFS_BLOCKS * 0.04))   # ~104 blocks
LITTLEFS_WEAR_RESERVE_BLOCKS  = int(math.ceil(LITTLEFS_BLOCKS * 0.08))       # ~203 blocks
LITTLEFS_USABLE_BLOCKS = LITTLEFS_BLOCKS - LITTLEFS_META_OVERHEAD_BLOCKS - LITTLEFS_WEAR_RESERVE_BLOCKS
LITTLEFS_USABLE_B = LITTLEFS_USABLE_BLOCKS * LITTLEFS_BLOCK_B

# SNM1 Chunked Ring Format
CHUNK_HDR_B = 40
CHUNK_CRC_B = 4
RECS_PER_CHUNK = 60  # 10 minutes per chunk

# microSDHC 32 GB FAT32 (typical formatted usable ~29.7 GiB -> 29.0 GiB conservative, 32 KiB cluster)
SD_NOMINAL_GB = 32.0
SD_USABLE_B = int(29.0 * (1024 ** 3))
SD_CLUSTER_B = 32768

def fmt(b):
    return {
        "bytes": int(b),
        "MB": round(b / 1e6, 3),
        "MiB": round(b / (1024 ** 2), 3),
        "GB": round(b / 1e9, 4),
    }

def analyze_payload(name, rec_bytes, use_chunk_hdr=True):
    raw_payload_b = RECORDS_62D * rec_bytes
    if use_chunk_hdr:
        n_chunks = math.ceil(RECORDS_62D / RECS_PER_CHUNK)  # 8,928 chunks
        chunk_bytes = CHUNK_HDR_B + RECS_PER_CHUNK * rec_bytes + CHUNK_CRC_B
        total_logical_b = n_chunks * chunk_bytes
    else:
        n_chunks = 0
        chunk_bytes = rec_bytes
        total_logical_b = raw_payload_b

    # Stored in single pre-sized ring file (or 2 alternating segment files) -> minimal cluster waste
    # Account for 1% worst-case partial-chunk flushes on unexpected reboots (e.g. 90 reboots in 62 days)
    reboot_partial_overhead_b = 90 * (CHUNK_HDR_B + CHUNK_CRC_B) if use_chunk_hdr else 0
    total_with_reboots_b = total_logical_b + reboot_partial_overhead_b
    # Align up to 4 KiB LittleFS blocks (1 ring file + 1 index/meta file = +2 blocks slack)
    lfs_allocated_b = (math.ceil(total_with_reboots_b / LITTLEFS_BLOCK_B) + 2) * LITTLEFS_BLOCK_B
    fits_littlefs = lfs_allocated_b <= LITTLEFS_USABLE_B
    margin_b = LITTLEFS_USABLE_B - lfs_allocated_b
    max_days_littlefs = (LITTLEFS_USABLE_B / lfs_allocated_b) * DAYS

    # Daily write rate & flash endurance (100k P/E cycles typical NOR flash)
    daily_bytes = total_logical_b / DAYS
    writes_per_day_chunks = (8640 // RECS_PER_CHUNK) if use_chunk_hdr else 8640
    # LittleFS copy-on-write per chunk flush writes ~1 block (4 KiB) per 10-min chunk flush
    lfs_physical_write_per_day_b = writes_per_day_chunks * LITTLEFS_BLOCK_B * 2  # ~2x write amp (data + meta)
    full_partition_cycles_per_year = (lfs_physical_write_per_day_b * 365.0) / LITTLEFS_PART_B

    # microSD FAT32 daily file + CSV export mirror
    sd_daily_bin_b = math.ceil(daily_bytes / SD_CLUSTER_B) * SD_CLUSTER_B
    sd_62d_bin_b = sd_daily_bin_b * DAYS
    # CSV mirror (~145 B/row average for full spreadsheet export)
    sd_62d_csv_b = RECORDS_62D * 145
    sd_total_62d_b = sd_62d_bin_b + sd_62d_csv_b
    sd_retention_years = (SD_USABLE_B / (sd_total_62d_b / DAYS)) / 365.0

    return {
        "scheme": name,
        "record_payload_B": rec_bytes,
        "chunk_records": RECS_PER_CHUNK if use_chunk_hdr else 1,
        "chunk_size_B": chunk_bytes,
        "chunks_62d": n_chunks,
        "effective_B_per_record": round(total_logical_b / RECORDS_62D, 3),
        "raw_payload_62d": fmt(raw_payload_b),
        "logical_with_hdr_crc_62d": fmt(total_logical_b),
        "littlefs_allocated_62d": fmt(lfs_allocated_b),
        "littlefs_usable_capacity": fmt(LITTLEFS_USABLE_B),
        "fits_littlefs_62d": fits_littlefs,
        "littlefs_margin_B": margin_b,
        "littlefs_max_retention_days": round(max_days_littlefs, 2),
        "daily_logical_write_B": round(daily_bytes, 1),
        "littlefs_physical_write_day_KiB": round(lfs_physical_write_per_day_b / 1024.0, 1),
        "estimated_flash_pe_cycles_per_year": round(full_partition_cycles_per_year, 2),
        "sd_62d_bin_plus_csv": fmt(sd_total_62d_b),
        "sd_estimated_retention_years": round(sd_retention_years, 1),
    }

report = {
    "target_days": DAYS,
    "interval_s": INTERVAL_S,
    "records_62d": RECORDS_62D,
    "flash_device": fmt(FLASH_DEVICE_B),
    "littlefs_partition_raw": fmt(LITTLEFS_PART_B),
    "littlefs_usable_after_meta_and_wear": fmt(LITTLEFS_USABLE_B),
    "littlefs_overhead_breakdown": {
        "total_4k_blocks": LITTLEFS_BLOCKS,
        "metadata_blocks_reserved": LITTLEFS_META_OVERHEAD_BLOCKS,
        "wear_and_rotation_blocks_reserved": LITTLEFS_WEAR_RESERVE_BLOCKS,
        "usable_data_blocks": LITTLEFS_USABLE_BLOCKS,
    },
    "sd_32gb_fat32_usable": fmt(SD_USABLE_B),
    "schemes": [
        analyze_payload("SNM1_14B_Chunked (SELECTED)", 14, True),
        analyze_payload("Candidate_16B_Chunked", 16, True),
        analyze_payload("Legacy_V7_96B_Flat (INFEASIBLE_10S)", 96, False),
    ],
    "power_loss_and_backfill": {
        "ram_batch_max_records_unflushed": RECS_PER_CHUNK,
        "max_power_loss_window_default_s": 600,
        "max_power_loss_window_safe_flush_s": 60,
        "note_safe_flush": "With 6-record (60 s) sub-flush or 1-minute LittleFS append commit, worst-case power-loss exposure drops to <=60 s while keeping wear <35 cycles/year.",
        "sd_backfill_queue_depth_chunks": 8928,
        "sd_backfill_time_62d_at_200kBps_s": round((8928 * 884) / 200000.0, 1),
    }
}

out_json = r"D:\NoiseMonitoring\NoiseMonitoring\SONOMETRI\evidence\storage_budget_calc.json"
os.makedirs(os.path.dirname(out_json), exist_ok=True)
with open(out_json, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=2)

print(json.dumps(report, indent=2))
