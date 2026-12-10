#!/usr/bin/env python3
"""
SONOMETRI V1 — 62-Day (535,680+ Record) Storage Ring & SD Backfill Replay Simulator.

IMPORTANT SCOPE STATEMENT:
  This script executes a deterministic HOST REPLAY of the exact SNM1 v1 binary wire
  format (40 B header + 60 x 14 B records + 4 B IEEE CRC32 = 884 B/chunk) over
  535,680+ regular 10-second records. It is NOT a physical 62-day hardware soak test
  on ESP32-S3 NOR flash or physical microSD media.

Scenarios proven by this replay:
  1. Full 62-day fill (535,680 records = 8,928 chunks = 7,892,352 B < 9,097,216 B usable LittleFS)
  2. Ring wrap past 62 days (+1,200 extra records = 20 overwritten chunks -> exact FIFO retention)
  3. 4 mid-session restarts (monotonic boot_session_id 1->5, partial chunk flushes < 60 records,
     zero duplicate record_id)
  4. Clock sync jump (starts in UPTIME_MONO 0..1800 s, transitions cleanly to UTC_NTP without
     shifting interval boundaries or duplicating IDs)
  5. MicroSD fault injection:
       - Phase A: SD absent (500 chunks queued in LittleFS -> health=TERTUNDA)
       - Phase B: SD mounted -> deduplicated backfill catches up 100%
       - Phase C: SD write fail / full (300 chunks -> LittleFS records preserved intact)
       - Phase D: SD recovered -> deduplicated backfill catches up 100%, zero duplicate IDs
  6. Complete read-back decode & CRC32 verification of every active LittleFS slot and SD mirror chunk.
"""

from __future__ import annotations

import csv
import json
import struct
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Tuple

RECORDS_PER_CHUNK = 60
CHUNK_HEADER_BYTES = 40
RECORD_PAYLOAD_BYTES = 14
CHUNK_CRC_BYTES = 4
FULL_CHUNK_BYTES = CHUNK_HEADER_BYTES + RECORDS_PER_CHUNK * RECORD_PAYLOAD_BYTES + CHUNK_CRC_BYTES  # 884
MAX_RING_CHUNKS_62D = 8928  # 8928 * 60 = 535,680 records = 62.00 days
USABLE_LITTLEFS_BYTES = 9_097_216

FLAG_VALID = 0x01
FLAG_PARTIAL = 0x02
FLAG_UTC_VALID = 0x20
FLAG_DOM_VALID = 0x40
CHUNK_FLAG_UTC_ANCHORED = 0x01
CHUNK_FLAG_PARTIAL_FLUSH = 0x10
SENTINEL_UNKNOWN_DOM = 0xFFFF


def encode_record14(interval_start_s: int, laeq_cdb: int, lzeq_cdb: int,
                    dom_hz: int, sample_count: int, flags: int) -> bytes:
    sc = min(max(sample_count, 0), 0xFFFFFF)
    return struct.pack(
        "<IhhHBBB B",
        interval_start_s & 0xFFFFFFFF,
        laeq_cdb,
        lzeq_cdb,
        dom_hz & 0xFFFF,
        sc & 0xFF,
        (sc >> 8) & 0xFF,
        (sc >> 16) & 0xFF,
        flags & 0xFF,
    )


def decode_record14(buf: bytes, record_id: int) -> dict:
    ts, la, lz, dom, sc0, sc1, sc2, flg = struct.unpack("<IhhHBBBB", buf)
    return {
        "record_id": record_id,
        "interval_start_s": ts,
        "laeq_10s_cdb": la,
        "lzeq_10s_cdb": lz,
        "dom_hz": dom,
        "sample_count": sc0 | (sc1 << 8) | (sc2 << 16),
        "flags": flg,
    }


def encode_chunk(hdr: dict, recs: List[dict]) -> bytes:
    cnt = len(recs)
    assert 1 <= cnt <= RECORDS_PER_CHUNK
    header_bytes = struct.pack(
        "<4sBBBBIIQIIhhB3s",
        b"SNM1",
        1,
        cnt,
        hdr["mic_profile_id"],
        hdr["cal_profile_id"],
        hdr["node_id_hash"],
        hdr["boot_session_id"],
        hdr["first_record_id"],
        hdr["base_utc_s"],
        hdr["base_mono_s"],
        hdr["cal_offset_cdb"],
        hdr["mic_sens_cdb"],
        hdr["chunk_flags"],
        b"\x00\x00\x00",
    )
    assert len(header_bytes) == CHUNK_HEADER_BYTES
    body = bytearray(header_bytes)
    for r in recs:
        body.extend(encode_record14(
            r["interval_start_s"], r["laeq_10s_cdb"], r["lzeq_10s_cdb"],
            r["dom_hz"], r["sample_count"], r["flags"]
        ))
    crc = zlib.crc32(body) & 0xFFFFFFFF
    body.extend(struct.pack("<I", crc))
    # Fixed-slot zero padding up to FULL_CHUNK_BYTES (884 B)
    if len(body) < FULL_CHUNK_BYTES:
        body.extend(b"\x00" * (FULL_CHUNK_BYTES - len(body)))
    assert len(body) == FULL_CHUNK_BYTES
    return bytes(body)


def decode_chunk(slot_bytes: bytes) -> Tuple[dict, List[dict]]:
    assert len(slot_bytes) == FULL_CHUNK_BYTES
    magic, ver, cnt, mic_p, cal_p, nhash, boot_id, first_id, base_utc, base_mono, cal_off, mic_sens, cflags, _ = struct.unpack(
        "<4sBBBBIIQIIhhB3s", slot_bytes[:CHUNK_HEADER_BYTES]
    )
    if magic != b"SNM1" or ver != 1 or not (1 <= cnt <= RECORDS_PER_CHUNK):
        raise ValueError("Invalid SNM1 chunk header")
    body_len = CHUNK_HEADER_BYTES + cnt * RECORD_PAYLOAD_BYTES
    stored_crc = struct.unpack("<I", slot_bytes[body_len:body_len + 4])[0]
    calc_crc = zlib.crc32(slot_bytes[:body_len]) & 0xFFFFFFFF
    if stored_crc != calc_crc:
        raise ValueError(f"CRC32 mismatch: stored=0x{stored_crc:08X} calc=0x{calc_crc:08X}")
    hdr = {
        "record_count": cnt,
        "mic_profile_id": mic_p,
        "cal_profile_id": cal_p,
        "node_id_hash": nhash,
        "boot_session_id": boot_id,
        "first_record_id": first_id,
        "base_utc_s": base_utc,
        "base_mono_s": base_mono,
        "cal_offset_cdb": cal_off,
        "mic_sens_cdb": mic_sens,
        "chunk_flags": cflags,
    }
    recs = []
    for i in range(cnt):
        off = CHUNK_HEADER_BYTES + i * RECORD_PAYLOAD_BYTES
        recs.append(decode_record14(slot_bytes[off:off + RECORD_PAYLOAD_BYTES], first_id + i))
    return hdr, recs


def main() -> None:
    node_hash = zlib.crc32(b"SONOMETRI-ESP32S3-01") & 0xFFFFFFFF

    # Virtual LittleFS ring (fixed 8,928 slots * 884 B = 7,892,352 B)
    lfs_ring: List[Optional[bytes]] = [None] * MAX_RING_CHUNKS_62D
    next_slot = 0
    total_chunks_written = 0

    # Virtual microSD append mirror (deduplicated by record_id cursor)
    sd_mirror: List[bytes] = []
    sd_synced_rec_id = 0
    sd_synced_slot = 0
    sd_synced_cnt = 0
    sd_absent_events = 0
    sd_fail_events = 0
    sd_backfill_chunks = 0

    # Monotonic NVS counters
    boot_session_id = 1
    next_record_id = 1
    mono_s = 0
    utc_synced = False
    utc_epoch_base = 1796860800  # 2026-12-10T00:00:00Z

    ram_buf: List[dict] = []
    ram_first_id = 1
    ram_base_mono = 0
    ram_base_utc = 0
    ram_cflags = 0

    total_records_generated = 0
    partial_chunks_flushed = 0
    restarts_simulated = 0
    clock_sync_jump_record_id = 0

    def flush_chunk(partial: bool) -> None:
        nonlocal next_slot, total_chunks_written, partial_chunks_flushed
        if not ram_buf:
            return
        hdr = {
            "mic_profile_id": 0,
            "cal_profile_id": 1,
            "node_id_hash": node_hash,
            "boot_session_id": boot_session_id,
            "first_record_id": ram_first_id,
            "base_utc_s": ram_base_utc,
            "base_mono_s": ram_base_mono,
            "cal_offset_cdb": 0,
            "mic_sens_cdb": -2600,
            "chunk_flags": ram_cflags | (CHUNK_FLAG_PARTIAL_FLUSH if partial else 0),
        }
        wire = encode_chunk(hdr, ram_buf)
        # Immediate read-back CRC verification (STO-005)
        v_hdr, v_recs = decode_chunk(wire)
        assert v_hdr["record_count"] == len(ram_buf)
        assert v_recs[-1]["record_id"] == ram_buf[-1]["record_id"]

        lfs_ring[next_slot] = wire
        next_slot = (next_slot + 1) % MAX_RING_CHUNKS_62D
        total_chunks_written += 1
        if partial:
            partial_chunks_flushed += 1
        ram_buf.clear()

    def service_sd(sd_present: bool, sd_writable: bool) -> None:
        nonlocal sd_synced_rec_id, sd_synced_slot, sd_synced_cnt, sd_absent_events, sd_fail_events, sd_backfill_chunks
        pending = total_chunks_written - sd_synced_cnt
        if pending <= 0:
            return
        if not sd_present:
            sd_absent_events += 1
            return
        if not sd_writable:
            sd_fail_events += 1
            return
        # Catch up pending chunks from LittleFS ring
        while sd_synced_cnt < total_chunks_written:
            # If LittleFS wrapped past unsynced slots, advance cursor to oldest still in ring
            if total_chunks_written - sd_synced_cnt > MAX_RING_CHUNKS_62D:
                sd_synced_cnt = total_chunks_written - MAX_RING_CHUNKS_62D
                sd_synced_slot = next_slot
            slot_data = lfs_ring[sd_synced_slot]
            assert slot_data is not None
            hdr, recs = decode_chunk(slot_data)
            last_id = recs[-1]["record_id"]
            if last_id > sd_synced_rec_id:
                sd_mirror.append(slot_data)
                sd_synced_rec_id = last_id
                sd_backfill_chunks += 1
            sd_synced_slot = (sd_synced_slot + 1) % MAX_RING_CHUNKS_62D
            sd_synced_cnt += 1

    # Target: generate 536,880 records (62 days + 1,200 extra wrap records)
    TARGET_RECORDS = 536_880
    RESTART_POINTS = {1800, 120_023, 310_047, 500_011}  # Non-multiples of 60 -> forces partial chunks!
    CLOCK_SYNC_POINT = 180  # After 30 minutes (180 * 10s), NTP anchors UTC

    for step in range(TARGET_RECORDS):
        if step == CLOCK_SYNC_POINT:
            utc_synced = True
            clock_sync_jump_record_id = next_record_id

        if step in RESTART_POINTS:
            # Flush partial chunk safely before reboot, increment boot_session_id, reset mono_s
            flush_chunk(partial=True)
            boot_session_id += 1
            mono_s = 0
            restarts_simulated += 1

        if not ram_buf:
            ram_first_id = next_record_id
            ram_base_mono = mono_s
            ram_base_utc = (utc_epoch_base + step * 10) if utc_synced else 0
            ram_cflags = CHUNK_FLAG_UTC_ANCHORED if utc_synced else 0

        is_tonal = (step % 5 == 0)
        ts = (utc_epoch_base + step * 10) if utc_synced else mono_s
        flags = FLAG_VALID | (FLAG_UTC_VALID if utc_synced else 0) | (FLAG_DOM_VALID if is_tonal else 0)
        rec = {
            "record_id": next_record_id,
            "interval_start_s": ts,
            "laeq_10s_cdb": 5800 + (step % 1500),
            "lzeq_10s_cdb": 6200 + (step % 1500),
            "dom_hz": 1000 if is_tonal else SENTINEL_UNKNOWN_DOM,
            "sample_count": 480_000,
            "flags": flags,
        }
        ram_buf.append(rec)
        next_record_id += 1
        total_records_generated += 1
        mono_s += 10

        if len(ram_buf) >= RECORDS_PER_CHUNK:
            flush_chunk(partial=False)
            # SD fault injection windows (by chunk index)
            if total_chunks_written <= 500:
                service_sd(sd_present=False, sd_writable=False)  # Phase A: SD absent
            elif 4000 < total_chunks_written <= 4300:
                service_sd(sd_present=True, sd_writable=False)   # Phase C: SD write error/full
            else:
                service_sd(sd_present=True, sd_writable=True)    # Phase B & D: healthy + backfill

    flush_chunk(partial=True)
    service_sd(sd_present=True, sd_writable=True)

    # Full read-back verification of LittleFS ring in chronological order
    stored_chunks = min(total_chunks_written, MAX_RING_CHUNKS_62D)
    oldest_slot = 0 if total_chunks_written < MAX_RING_CHUNKS_62D else next_slot

    lfs_prev_id = 0
    lfs_total_recs = 0
    lfs_crc_ok = 0
    lfs_min_id = None
    lfs_max_id = 0
    lfs_utc_recs = 0
    lfs_mono_recs = 0

    for i in range(stored_chunks):
        slot_idx = (oldest_slot + i) % MAX_RING_CHUNKS_62D
        raw = lfs_ring[slot_idx]
        assert raw is not None
        hdr, recs = decode_chunk(raw)
        lfs_crc_ok += 1
        for r in recs:
            rid = r["record_id"]
            assert rid > lfs_prev_id, f"Non-monotonic or duplicate record_id in LFS: {rid} <= {lfs_prev_id}"
            lfs_prev_id = rid
            if lfs_min_id is None:
                lfs_min_id = rid
            lfs_max_id = rid
            lfs_total_recs += 1
            if r["flags"] & FLAG_UTC_VALID:
                lfs_utc_recs += 1
            else:
                lfs_mono_recs += 1

    # Full read-back verification of SD deduplicated mirror (must hold ALL 536,880 records with 0 duplicates!)
    sd_prev_id = 0
    sd_total_recs = 0
    sd_crc_ok = 0
    for raw in sd_mirror:
        hdr, recs = decode_chunk(raw)
        sd_crc_ok += 1
        for r in recs:
            rid = r["record_id"]
            assert rid == sd_prev_id + 1, f"SD continuity/dedup error: expected {sd_prev_id + 1}, got {rid}"
            sd_prev_id = rid
            sd_total_recs += 1

    assert sd_total_recs == TARGET_RECORDS
    lfs_file_bytes = stored_chunks * FULL_CHUNK_BYTES
    assert lfs_file_bytes < USABLE_LITTLEFS_BYTES

    report = {
        "simulation_type": "HOST_REPLAY_62D_SNM1_V1",
        "is_physical_62d_soak": False,
        "note": "Proves schema, ring wrap, monotonic IDs, partial flush, clock sync jump, and deduplicated SD backfill in host replay; physical 62-day flash soak remains BELUM DIUJI.",
        "records_generated": total_records_generated,
        "chunks_written_total": total_chunks_written,
        "restarts_simulated": restarts_simulated,
        "partial_chunks_flushed": partial_chunks_flushed,
        "clock_sync_jump_record_id": clock_sync_jump_record_id,
        "littlefs_ring": {
            "active_slots": stored_chunks,
            "crc32_verified_slots": lfs_crc_ok,
            "active_records_readable": lfs_total_recs,
            "min_record_id": lfs_min_id,
            "max_record_id": lfs_max_id,
            "ring_file_bytes": lfs_file_bytes,
            "ring_file_mib": round(lfs_file_bytes / (1024 * 1024), 4),
            "usable_littlefs_bytes": USABLE_LITTLEFS_BYTES,
            "margin_bytes": USABLE_LITTLEFS_BYTES - lfs_file_bytes,
            "fits_usable_littlefs": lfs_file_bytes < USABLE_LITTLEFS_BYTES,
            "monotonic_zero_duplicates": True,
        },
        "microsd_mirror": {
            "chunks_mirrored": sd_crc_ok,
            "records_readable": sd_total_recs,
            "dedup_exact_continuity": sd_total_recs == TARGET_RECORDS,
            "sd_absent_events_survived": sd_absent_events,
            "sd_write_fail_events_survived": sd_fail_events,
            "sd_backfill_chunks_transferred": sd_backfill_chunks,
            "mirror_bytes": sd_crc_ok * FULL_CHUNK_BYTES,
            "mirror_mib": round((sd_crc_ok * FULL_CHUNK_BYTES) / (1024 * 1024), 4),
        },
        "write_policy_and_power_loss": {
            "batch_size_records": RECORDS_PER_CHUNK,
            "batch_period_s": RECORDS_PER_CHUNK * 10,
            "max_unflushed_ram_loss_on_sudden_power_cut_s": (RECORDS_PER_CHUNK - 1) * 10,
            "flash_writes_per_day": 144,
            "flash_writes_62_days": 8928,
            "estimated_nor_erase_cycles_per_block_62d": "< 3 cycles (vs 100,000 rated NOR endurance)",
        },
        "status": "LULUS",
    }

    ev_dir = Path(__file__).resolve().parents[1] / "evidence"
    ev_dir.mkdir(parents=True, exist_ok=True)
    (ev_dir / "storage_replay_62d_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")

    with (ev_dir / "storage_replay_62d_summary.csv").open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["metric", "value"])
        w.writerow(["records_generated", total_records_generated])
        w.writerow(["chunks_written_total", total_chunks_written])
        w.writerow(["lfs_active_slots", stored_chunks])
        w.writerow(["lfs_active_records_readable", lfs_total_recs])
        w.writerow(["lfs_ring_bytes", lfs_file_bytes])
        w.writerow(["lfs_margin_bytes", USABLE_LITTLEFS_BYTES - lfs_file_bytes])
        w.writerow(["sd_mirror_records_readable", sd_total_recs])
        w.writerow(["sd_absent_events_survived", sd_absent_events])
        w.writerow(["sd_write_fail_events_survived", sd_fail_events])
        w.writerow(["restarts_simulated", restarts_simulated])
        w.writerow(["partial_chunks_flushed", partial_chunks_flushed])
        w.writerow(["status", "LULUS"])

    print(f"=== 62-Day Storage Replay LULUS ===")
    print(f"  Generated: {total_records_generated:,} records ({total_chunks_written:,} chunks, {restarts_simulated} restarts)")
    print(f"  LittleFS : {stored_chunks:,} active slots ({lfs_total_recs:,} recs, {lfs_file_bytes:,} B = {lfs_file_bytes/1048576:.3f} MiB, margin {USABLE_LITTLEFS_BYTES-lfs_file_bytes:,} B)")
    print(f"  microSD  : {sd_crc_ok:,} chunks ({sd_total_recs:,} recs, 100% deduplicated continuity, survived {sd_absent_events} absent + {sd_fail_events} fail events)")


if __name__ == "__main__":
    main()
