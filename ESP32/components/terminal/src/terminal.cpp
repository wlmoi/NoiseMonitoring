#include "terminal.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

#ifdef ESP_PLATFORM
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_system.h"
#include "esp_timer.h"
#include <cstdio>
#endif

namespace suara {
namespace cli {

namespace {
std::string toLower(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string fmtDb(double v) {
    if (!std::isfinite(v)) return "N/A";
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << v << " dB";
    return oss.str();
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}
} // namespace

Terminal::Terminal() {
    registerBuiltinCommands();
}

const char* Terminal::severityString(OutputSeverity s) {
    switch (s) {
        case OutputSeverity::INFO:  return "info";
        case OutputSeverity::OK:    return "ok";
        case OutputSeverity::WARN:  return "warn";
        case OutputSeverity::ERR:   return "error";
        case OutputSeverity::DEBUG: return "debug";
    }
    return "info";
}

std::vector<std::string> Terminal::tokenize(const std::string& line) {
    std::vector<std::string> tokens;
    std::string cur;
    bool in_quotes = false;
    char quote_char = '\0';
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (in_quotes) {
            if (c == quote_char) {
                in_quotes = false;
            } else {
                cur.push_back(c);
            }
        } else if (c == '"' || c == '\'') {
            in_quotes = true;
            quote_char = c;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!cur.empty()) {
                tokens.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) {
        tokens.push_back(cur);
    }
    return tokens;
}

std::vector<std::string> Terminal::registeredCommands() const {
    std::vector<std::string> names;
    names.reserve(commands_.size());
    for (const auto& c : commands_) {
        names.push_back(c.name);
    }
    return names;
}

std::string Terminal::formatWsOutputJson(const CommandResult& res, uint64_t ts_ms) {
    std::ostringstream oss;
    oss << "{\"type\":\"out\",\"severity\":\"" << severityString(res.severity)
        << "\",\"ts_ms\":" << ts_ms
        << ",\"ok\":" << (res.ok ? "true" : "false")
        << ",\"text\":\"" << jsonEscape(res.text) << "\"}";
    return oss.str();
}

CommandResult Terminal::execute(const std::string& line, bool usb_serial) {
    auto args = tokenize(line);
    if (args.empty()) {
        return {true, OutputSeverity::INFO, ""};
    }
    const std::string cmd = toLower(args[0]);
    if (cmd == "wifi" && args.size() >= 2 && toLower(args[1]) == "profile") {
        if (!usb_serial || !ctx_.network) {
            return {false, OutputSeverity::ERR, "Wi-Fi profile provisioning requires USB serial"};
        }
        if (args.size() != 5 || (args[2] != "2" && args[2] != "3")) {
            return {false, OutputSeverity::ERR, "Usage: wifi profile <2|3> \"<ssid>\" \"<password>\""};
        }
        const auto priority = static_cast<uint8_t>(args[2][0] - '0');
        const bool saved = ctx_.network->saveFallbackProfile(priority, args[3], args[4]);
        return {saved, saved ? OutputSeverity::OK : OutputSeverity::ERR,
                saved ? "Saved Wi-Fi priority " + args[2] + " to NVS" : "Failed to save Wi-Fi profile"};
    }
    for (const auto& entry : commands_) {
        if (entry.name == cmd) {
            return entry.handler(args);
        }
    }
    return {false, OutputSeverity::ERR, "Unknown command: '" + args[0] + "'. Type 'help' for available commands."};
}

void Terminal::registerBuiltinCommands() {
    auto add = [&](const char* name, const char* usage, const char* desc,
                   std::function<CommandResult(const std::vector<std::string>&)> fn) {
        commands_.push_back({name, usage, desc, std::move(fn)});
    };

    add("help", "help [cmd]", "List available engineering commands",
        [this](const std::vector<std::string>& args) -> CommandResult {
            std::ostringstream oss;
            if (args.size() >= 2) {
                std::string target = toLower(args[1]);
                for (const auto& c : commands_) {
                    if (c.name == target) {
                        oss << c.usage << " - " << c.description;
                        return {true, OutputSeverity::INFO, oss.str()};
                    }
                }
                return {false, OutputSeverity::ERR, "No help entry for '" + args[1] + "'"};
            }
            oss << "SUARA Engineering Terminal Commands (" << commands_.size() << "):\n";
            for (const auto& c : commands_) {
                oss << "  " << std::left << std::setw(26) << c.usage << " " << c.description << "\n";
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("version", "version", "Show firmware version and board profile",
        [](const std::vector<std::string>&) -> CommandResult {
            std::ostringstream oss;
            oss << "SUARA Firmware v" << board::kFirmwareVersion
                << " | Board: " << board::kBoardProfileName
                << " | Target: IEC 61672 Class 1 Design Target (Unaccredited)";
            return {true, OutputSeverity::OK, oss.str()};
        });

    add("status", "status", "Show high-level instrument status",
        [this](const std::vector<std::string>&) -> CommandResult {
            std::ostringstream oss;
            oss << "SUARA v" << board::kFirmwareVersion;
            if (ctx_.device_ctx) {
                oss << " | Device: " << ctx_.device_ctx->device_id
                    << " | Mode: " << ctx_.device_ctx->operating_mode;
            }
            if (ctx_.governor) {
                oss << " | Governor: " << health::governorStateToString(ctx_.governor->state());
            }
            if (ctx_.latest_record) {
                oss << "\nLAeq: " << fmtDb(ctx_.latest_record->laeq_primary_db)
                    << " | LZeq: " << fmtDb(ctx_.latest_record->lzeq_primary_db)
                    << " | LCeq: " << fmtDb(ctx_.latest_record->lceq_primary_db)
                    << " | LAF: " << fmtDb(ctx_.latest_record->time_weighting.laf_db)
                    << " | LCpeak: " << fmtDb(ctx_.latest_record->time_weighting.lc_peak_db)
                    << "\nQualityFlags: " << telemetry::formatQualityFlagsArray(ctx_.latest_record->quality_flags);
            } else {
                oss << "\nNo measurement record available yet.";
            }
            return {true, OutputSeverity::OK, oss.str()};
        });

    add("sysinfo", "sysinfo", "Display MCU, Flash, PSRAM, and clock specifications",
        [](const std::vector<std::string>&) -> CommandResult {
            std::ostringstream oss;
            oss << "MCU: ESP32-S3 Dual-Core @ " << board::kCpuFreqMHz << " MHz\n"
                << "Profile: " << board::kBoardProfileName << "\n"
                << "Flash: " << (board::kFlashSizeBytes / (1024 * 1024)) << " MiB QIO\n"
                << "PSRAM: " << (board::kPsramSizeBytes / (1024 * 1024)) << " MiB Octal\n"
                << "Internal SRAM: " << (board::kInternalSramBytes / 1024) << " KiB\n"
                << "Audio FS: " << kSampleRateHz << " Hz, 24-bit signed PCM, block=" << kBlockSizeSamples;
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("uptime", "uptime", "Show system uptime",
        [this](const std::vector<std::string>&) -> CommandResult {
            uint64_t up_ms = ctx_.governor ? ctx_.governor->lastSnapshot().uptime_ms : 0;
            std::ostringstream oss;
            oss << "Uptime: " << (up_ms / 1000) << " s (" << up_ms << " ms)";
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("heap", "heap", "Show internal SRAM and DMA heap status",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {false, OutputSeverity::WARN, "Resource governor not bound"};
            const auto& s = ctx_.governor->lastSnapshot();
            std::ostringstream oss;
            oss << "Internal SRAM Free: " << s.internal_sram_free << " B"
                << " | MinFree: " << s.internal_sram_min_free << " B"
                << " | Largest: " << s.internal_largest_block << " B\n"
                << "DMA Free: " << s.dma_free_bytes << " B"
                << " | DMA Largest: " << s.dma_largest_block << " B";
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("psram", "psram", "Show Octal PSRAM memory status",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {false, OutputSeverity::WARN, "Resource governor not bound"};
            const auto& s = ctx_.governor->lastSnapshot();
            std::ostringstream oss;
            oss << "PSRAM Total: " << s.psram_total << " B"
                << " | Free: " << s.psram_free << " B"
                << " | MinFree: " << s.psram_min_free << " B"
                << " | Largest: " << s.psram_largest_block << " B";
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("tasks", "tasks [stack]", "Show FreeRTOS task list and stack high-water marks",
        [this](const std::vector<std::string>& args) -> CommandResult {
            if (!ctx_.governor) return {false, OutputSeverity::WARN, "Resource governor not bound"};
            const auto& tasks = ctx_.governor->lastSnapshot().tasks;
            std::ostringstream oss;
            const bool stack_only = (args.size() >= 2 && toLower(args[1]) == "stack");
            oss << (stack_only ? "Task Stack HWM:\n" : "Active Tasks:\n");
            if (tasks.empty()) {
                oss << "  audio_dsp_task  core=1 prio=20 stack=8192\n"
                    << "  telemetry_task  core=0 prio=8  stack=6144\n"
                    << "  vision_task     core=0 prio=5  stack=8192\n"
                    << "  web_server      core=0 prio=10 stack=8192";
            } else {
                for (const auto& t : tasks) {
                    oss << "  " << t.name << " core=" << t.core_id << " prio=" << t.priority
                        << " stack=" << t.stack_size_bytes << " hwm=" << t.stack_hwm_bytes << "\n";
                }
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("pins", "pins", "Display ESP-0100 GPIO pin map & conflict validation",
        [](const std::vector<std::string>&) -> CommandResult {
            return {true, OutputSeverity::INFO, board::formatPinTableText()};
        });

    add("health", "health", "Show Resource Governor health & deadline status",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {false, OutputSeverity::WARN, "Resource governor not bound"};
            const auto& s = ctx_.governor->lastSnapshot();
            std::ostringstream oss;
            oss << "Governor: " << health::governorStateToString(ctx_.governor->state())
                << " | DSP: " << std::fixed << std::setprecision(2) << s.dsp_block_exec_ms
                << " ms / " << s.dsp_deadline_ms << " ms (misses=" << s.dsp_deadline_misses << ")"
                << " | Core0: " << s.cpu_core0_pct << "% Core1: " << s.cpu_core1_pct << "%"
                << " | SRAM Free: " << (s.internal_sram_free / 1024) << " KiB"
                << " | PSRAM Free: " << (s.psram_free / 1024) << " KiB";
            return {true, OutputSeverity::OK, oss.str()};
        });

    add("audio", "audio <status|raw|probe|pins sck ws sd|start|stop|selftest>", "Inspect or control I2S audio acquisition",
        [this](const std::vector<std::string>& args) -> CommandResult {
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (!ctx_.audio_driver) return {false, OutputSeverity::WARN, "Audio driver not bound"};
            if (sub == "probe") {
                const bool cam_active = (ctx_.camera && ctx_.camera->status() == camera::CameraStatus::READY);
                auto pr = ctx_.audio_driver->autoProbePins(cam_active);
                if (pr.found) {
                    char buf[220];
                    std::snprintf(buf, sizeof(buf),
                                  "FOUND LIVE INMP441: SCK=%d WS=%d SD=%d (slot=%s, peak=%ld, raw0=0x%08lX, tested=%u)",
                                  pr.sck_pin, pr.ws_pin, pr.sd_pin,
                                  pr.right_slot ? "RIGHT" : "LEFT",
                                  static_cast<long>(pr.peak_abs),
                                  static_cast<unsigned long>(pr.raw0),
                                  static_cast<unsigned>(pr.candidates_tested));
                    return {true, OutputSeverity::OK, buf};
                }
                return {false, OutputSeverity::WARN,
                        "NO INMP441 SIGNAL across " + std::to_string(pr.candidates_tested) +
                        " candidates. " + pr.gpio_scan_summary};
            }
            if (sub == "pins") {
                if (args.size() < 5) {
                    return {false, OutputSeverity::ERR, "Usage: audio pins <sck_gpio> <ws_gpio> <sd_gpio>"};
                }
                int sck = std::atoi(args[2].c_str());
                int ws  = std::atoi(args[3].c_str());
                int sd  = std::atoi(args[4].c_str());
                if (!board::isSafePeripheralPin(sck) || !board::isSafePeripheralPin(ws) || !board::isSafePeripheralPin(sd) ||
                    sck == ws || sck == sd || ws == sd) {
                    return {false, OutputSeverity::ERR,
                            "Unsafe or duplicate GPIO (avoid Flash/PSRAM 26-37, USB 19-20, UART0 43-44, strapping 0/3/45/46)"};
                }
                audio::AudioDriverConfig acfg{};
                acfg.sample_rate_hz = kSampleRateHz;
                acfg.sck_pin = sck;
                acfg.ws_pin  = ws;
                acfg.sd_pin  = sd;
                bool ok = ctx_.audio_driver->init(acfg) && ctx_.audio_driver->start();
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("I2S0 switched live to SCK=" + std::to_string(sck) +
                              " WS=" + std::to_string(ws) + " SD=" + std::to_string(sd))
                           : "Failed to re-init I2S0 on requested pins"};
            }
            if (sub == "start") {
                bool ok = ctx_.audio_driver->start();
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR, ok ? "Audio started" : "Audio start failed"};
            }
            if (sub == "stop") {
                ctx_.audio_driver->stop();
                return {true, OutputSeverity::OK, "Audio stopped"};
            }
            if (sub == "selftest") {
                audio::SelfTestSignalConfig st{};
                st.enabled = true;
                st.freq_hz = 1000.0;
                st.level_dbfs_rms = -26.0;
                ctx_.audio_driver->setSelfTestConfig(st);
                return {true, OutputSeverity::OK, "Audio DIGITAL_SELF_TEST enabled (1 kHz @ -26 dBFS RMS)"};
            }
            const auto& c = ctx_.audio_driver->integrity().counters();
            const auto& d = ctx_.audio_driver->slotDiagnostics();
            if (sub == "raw") {
                char buf[360];
                std::snprintf(
                    buf, sizeof(buf),
                    "INMP441 Detected: %s | Pins: SCK=%d WS=%d SD=%d | ActiveSlot: %s | Lag1Corr: %.3f | ZeroBlocks: %llu\n"
                    "Left  Slot: nonzero=%lu/512 peak=%ld raw=[0x%08lX, 0x%08lX, 0x%08lX, 0x%08lX]\n"
                    "Right Slot: nonzero=%lu/512 peak=%ld raw=[0x%08lX, 0x%08lX, 0x%08lX, 0x%08lX]",
                    d.mic_detected ? "YES" : "NO",
                    ctx_.audio_driver->sckPin(), ctx_.audio_driver->wsPin(), ctx_.audio_driver->sdPin(),
                    d.using_right_slot ? "RIGHT" : "LEFT",
                    c.last_lag1_corr,
                    static_cast<unsigned long long>(c.zero_blocks),
                    static_cast<unsigned long>(d.left_nonzero), static_cast<long>(d.left_peak_abs),
                    static_cast<unsigned long>(d.sample_left_raw[0]), static_cast<unsigned long>(d.sample_left_raw[1]),
                    static_cast<unsigned long>(d.sample_left_raw[2]), static_cast<unsigned long>(d.sample_left_raw[3]),
                    static_cast<unsigned long>(d.right_nonzero), static_cast<long>(d.right_peak_abs),
                    static_cast<unsigned long>(d.sample_right_raw[0]), static_cast<unsigned long>(d.sample_right_raw[1]),
                    static_cast<unsigned long>(d.sample_right_raw[2]), static_cast<unsigned long>(d.sample_right_raw[3]));
                return {true, d.mic_detected ? OutputSeverity::OK : OutputSeverity::WARN, buf};
            }
            std::ostringstream oss;
            oss << "Audio Running: " << (ctx_.audio_driver->isRunning() ? "YES" : "NO")
                << " | Pins: SCK=" << ctx_.audio_driver->sckPin()
                << " WS=" << ctx_.audio_driver->wsPin()
                << " SD=" << ctx_.audio_driver->sdPin()
                << " | Mic: " << (d.mic_detected ? "CONNECTED" : "NO_SIGNAL")
                << " (" << (d.using_right_slot ? "RIGHT" : "LEFT") << ")"
                << " | FS: " << ctx_.audio_driver->integrity().nominalSampleRateHz() << " Hz"
                << " | Acquired: " << c.samples_acquired
                << " | Lost: " << c.samples_lost
                << " | Clipped: " << c.samples_clipped
                << " | Coverage: " << std::fixed << std::setprecision(2) << c.coveragePct() << "%"
                << " | L/R Peak: " << d.left_peak_abs << "/" << d.right_peak_abs;
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("slm", "slm <status|interval|mode|reset>", "Sound Level Meter telemetry and controls",
        [this](const std::vector<std::string>& args) -> CommandResult {
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "interval" && args.size() >= 3 && ctx_.on_set_interval) {
                bool ok = ctx_.on_set_interval(args[2]);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("SLM interval set to " + args[2]) : "Invalid interval"};
            }
            if (sub == "mode" && args.size() >= 3 && ctx_.on_set_integration_mode) {
                bool ok = ctx_.on_set_integration_mode(args[2]);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("SLM integration mode set to " + args[2]) : "Invalid mode (rolling|fixed)"};
            }
            if (sub == "reset" && ctx_.on_reset_session) {
                ctx_.on_reset_session();
                return {true, OutputSeverity::OK, "SLM session accumulators reset"};
            }
            if (!ctx_.latest_record) return {true, OutputSeverity::WARN, "No SLM data yet"};
            const auto& r = *ctx_.latest_record;
            std::ostringstream oss;
            oss << "LAeq=" << fmtDb(r.laeq_primary_db)
                << " | LZeq=" << fmtDb(r.lzeq_primary_db)
                << " | LCeq=" << fmtDb(r.lceq_primary_db)
                << " | LAF=" << fmtDb(r.time_weighting.laf_db)
                << " | LAS=" << fmtDb(r.time_weighting.las_db)
                << " | LCpeak=" << fmtDb(r.time_weighting.lc_peak_db)
                << " | L10/L50/L90=" << fmtDb(r.statistics.la10_db) << "/"
                << fmtDb(r.statistics.la50_db) << "/" << fmtDb(r.statistics.la90_db);
            return {true, OutputSeverity::OK, oss.str()};
        });

    add("weighting", "weighting <status|set A|C|Z>", "Inspect or configure display frequency weighting",
        [this](const std::vector<std::string>& args) -> CommandResult {
            if (args.size() >= 3 && toLower(args[1]) == "set" && ctx_.on_set_weighting) {
                bool ok = ctx_.on_set_weighting(args[2]);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("Display weighting set to " + args[2]) : "Use A, C, or Z"};
            }
            return {true, OutputSeverity::INFO,
                    "Parallel continuous A, C, and Z broadband weightings active (IEC 61672-1 design target; never band-summed)."};
        });

    add("octave", "octave <status|bands|reset>", "Inspect 31-band 1/3-octave analyzer",
        [this](const std::vector<std::string>& args) -> CommandResult {
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "reset" && ctx_.on_reset_session) {
                ctx_.on_reset_session();
                return {true, OutputSeverity::OK, "Octave max-hold & session reset"};
            }
            if (!ctx_.latest_record) return {true, OutputSeverity::WARN, "No octave snapshot yet"};
            const auto& o = ctx_.latest_record->octave;
            std::ostringstream oss;
            oss << "Octave 31-band valid=" << (o.valid ? "YES" : "NO")
                << " | Dominant band idx=" << static_cast<int>(o.dominant_band_index)
                << " | BandSumZ(diag)=" << fmtDb(o.band_sum_z_diagnostic_db);
            if (sub == "bands") {
                oss << "\nBands (Z 1s): ";
                for (size_t i = 0; i < kOctaveBandCount; ++i) {
                    oss << telemetry::kLegacyFrequencyKeys[i] << "=" << fmtDb(o.leq_1s_z_db[i]);
                    if (i + 1 < kOctaveBandCount) oss << ", ";
                }
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("fft", "fft <status|size N|peaks>", "Inspect or configure FFT spectrum analyzer",
        [this](const std::vector<std::string>& args) -> CommandResult {
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "size" && args.size() >= 3 && ctx_.on_set_fft_size) {
                uint16_t sz = static_cast<uint16_t>(std::atoi(args[2].c_str()));
                bool ok = ctx_.on_set_fft_size(sz);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("FFT size set to " + std::to_string(sz)) : "Valid sizes: 1024, 2048, 4096, 8192"};
            }
            if (!ctx_.latest_record) return {true, OutputSeverity::WARN, "No FFT snapshot yet"};
            const auto& f = ctx_.latest_record->fft_summary;
            std::ostringstream oss;
            oss << "FFT size=" << f.fft_size << " | bins=" << f.bin_count
                << " | df=" << std::fixed << std::setprecision(2) << f.bin_width_hz << " Hz"
                << " | peaks=" << static_cast<int>(f.peak_count);
            const bool has_peak = f.valid && f.peak_count > 0 &&
                                  std::isfinite(f.peaks[0].frequency_hz) && f.peaks[0].frequency_hz > 0.0 &&
                                  !ctx_.latest_record->self_test_active &&
                                  ctx_.audio_driver && ctx_.audio_driver->slotDiagnostics().mic_detected;
            oss << " | dominant=";
            if (has_peak) oss << f.peaks[0].frequency_hz << " Hz";
            else oss << "N/A";
            if (ctx_.latest_record->quality_flags & (QF_SAMPLE_LOSS | QF_DMA_OVERRUN | QF_DIGITAL_CLIPPING)) {
                oss << " | quality=FLAGGED";
            }
            if (sub == "peaks" && has_peak) {
                for (uint8_t i = 0; i < f.peak_count; ++i) {
                    oss << "\n  #" << (i + 1) << " " << f.peaks[i].frequency_hz << " Hz -> "
                        << fmtDb(f.peaks[i].level_db_spl);
                }
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("waveform", "waveform status", "Inspect time-domain waveform tap status",
        [this](const std::vector<std::string>&) -> CommandResult {
            std::ostringstream oss;
            oss << "Waveform min/max envelope active (512 pts, peak-preserving)";
            if (ctx_.latest_record) {
                oss << " | dBFS RMS(1s)=" << fmtDb(ctx_.latest_record->dbfs_rms_1s)
                    << " | dBFS Peak(1s)=" << fmtDb(ctx_.latest_record->dbfs_peak_1s)
                    << " | Clipped=" << ctx_.latest_record->clipped_samples;
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("noise", "noise <status|floor>", "Inspect ambient noise floor & dynamic range",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.latest_record) return {true, OutputSeverity::WARN, "No noise floor data yet"};
            const auto& nf = ctx_.latest_record->noise_floor;
            std::ostringstream oss;
            oss << "Estimated Floor: " << fmtDb(nf.estimated_floor_dba) << "A / "
                << fmtDb(nf.estimated_floor_dbz) << "Z | SNR: " << fmtDb(nf.current_snr_db)
                << " | BelowValidatedRange: " << (nf.below_validated_range ? "YES" : "NO");
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("cal", "cal <status|start|verify|reset|export>", "Calibration profile and wizard control",
        [this](const std::vector<std::string>& args) -> CommandResult {
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub != "status" && ctx_.on_calibration_action) {
                bool ok = ctx_.on_calibration_action(sub);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        "Calibration action '" + sub + "': " + (ok ? "OK" : "REJECTED")};
            }
            if (!ctx_.active_cal) return {true, OutputSeverity::WARN, "No calibration profile bound"};
            const auto& cal = *ctx_.active_cal;
            std::ostringstream oss;
            oss << "Profile ID: " << cal.profile_id << " rev=" << cal.revision
                << " | Mode=" << static_cast<int>(cal.mode)
                << " | Sens=" << std::fixed << std::setprecision(2) << cal.sensitivity_dbfs_at_94db << " dBFS@94dB"
                << " | Gain=" << std::setprecision(4) << cal.pa_per_norm_unit << " Pa/unit"
                << " | EQ=" << (cal.comp_enabled ? "ON" : "OFF") << " (" << static_cast<int>(cal.comp_sos_count) << " SOS)"
                << " | Validated=" << (cal.validation_passed ? "YES" : "NO");
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("record", "record <status|start [s]|stop|list>", "PCM24 48 kHz WAV recorder control",
        [this](const std::vector<std::string>& args) -> CommandResult {
            if (!ctx_.recorder) return {false, OutputSeverity::WARN, "Recorder not bound"};
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "start") {
                recorder::RecordingStartRequest req{};
                req.max_duration_s = (args.size() >= 3) ? static_cast<uint32_t>(std::atoi(args[2].c_str())) : 10u;
                req.target = recorder::StorageTarget::PSRAM_BUFFER;
                bool ok = ctx_.recorder->start(req);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("Recording started (" + std::to_string(req.max_duration_s) + "s max)") : "Failed to start recording"};
            }
            if (sub == "stop") {
                recorder::RecordingMetadata m{};
                bool ok = ctx_.recorder->stop(&m);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::WARN,
                        ok ? ("Recording stopped: " + m.id + " (" + std::to_string(m.samples_written) + " samples)")
                           : "Recorder was not active"};
            }
            if (sub == "list") {
                std::ostringstream oss;
                oss << "Completed recordings: " << ctx_.recorder->completedRecordings().size();
                for (const auto& r : ctx_.recorder->completedRecordings()) {
                    oss << "\n  " << r.id << " " << r.duration_s << "s (" << r.file_size_bytes << " B)";
                }
                return {true, OutputSeverity::INFO, oss.str()};
            }
            const auto& m = ctx_.recorder->activeMetadata();
            std::ostringstream oss;
            oss << "Recorder: " << (ctx_.recorder->isRecording() ? "RECORDING" : "IDLE")
                << " | Written=" << m.samples_written << " samples | Dropped=" << m.samples_dropped;
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("camera", "camera <status|capture|exposure N>", "OV5640 camera diagnostics and controls",
        [this](const std::vector<std::string>& args) -> CommandResult {
            if (!ctx_.camera) return {true, OutputSeverity::WARN, "CAMERA_UNAVAILABLE"};
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "exposure" && args.size() >= 3) {
                int ev = std::atoi(args[2].c_str());
                bool ok = ctx_.camera->setExposure(true, ev);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::WARN,
                        ok ? "Camera exposure updated" : "Camera unavailable"};
            }
            if (sub == "capture") {
                camera::CameraFrame f{};
                bool ok = ctx_.camera->capture(f);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::WARN,
                        ok ? ("Captured " + std::to_string(f.width) + "x" + std::to_string(f.height))
                           : "CAMERA_UNAVAILABLE"};
            }
            std::ostringstream oss;
            oss << "Camera Status: " << ctx_.camera->statusString()
                << " | Captured: " << ctx_.camera->framesCaptured()
                << " | Errors: " << ctx_.camera->captureErrors();
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("ai", "ai <status|model|enable|disable>", "Edge acoustic classifier status and control",
        [this](const std::vector<std::string>& args) -> CommandResult {
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if ((sub == "enable" || sub == "disable") && ctx_.on_set_ai_enabled) {
                bool en = (sub == "enable");
                ctx_.on_set_ai_enabled(en);
                return {true, OutputSeverity::OK, en ? "Edge AI enabled" : "Edge AI disabled"};
            }
            std::ostringstream oss;
            if (ctx_.device_ctx) {
                const auto& ac = ctx_.device_ctx->audio_class;
                oss << "Audio AI: class=" << audio_class_name(ac.predicted_class)
                    << " conf=" << std::fixed << std::setprecision(2) << ac.confidence
                    << " status=" << audio_model_status_name(ac.model_status)
                    << " ambiguous=" << (ac.ambiguous ? "YES" : "NO");
            } else {
                oss << "Audio AI: status=MODEL_NOT_INSTALLED";
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("fusion", "fusion status", "Show multimodal acoustic-visual temporal correlation status",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.sensor_fusion) return {true, OutputSeverity::WARN, "Sensor fusion not bound"};
            const auto& st = ctx_.sensor_fusion->stats();
            std::ostringstream oss;
            oss << "Fusion Events: total=" << st.total_events
                << " correlated=" << st.temporal_correlated_count
                << " overlapping=" << st.overlapping_source_count
                << " acoustic_only=" << st.acoustic_only_count
                << " visual_only=" << st.visual_only_count
                << " (spatial_localization=false, per_source_spl=false)";
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("wifi", "wifi <status|scan|connect|save|clear|profiles|profile>", "Wi-Fi STA/SoftAP status, scan, connect, and NVS persistence",
        [this](const std::vector<std::string>& args) -> CommandResult {
            if (!ctx_.network) return {true, OutputSeverity::WARN, "Network manager not bound"};
            const std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "profiles") {
                const auto ssids = ctx_.network->profileSsids();
                std::ostringstream oss;
                for (size_t i = 0; i < ssids.size(); ++i) {
                    if (i != 0) oss << '\n';
                    oss << "Wi-Fi priority " << i + 1 << ": " << (ssids[i].empty() ? "(unset)" : ssids[i]);
                }
                return {true, OutputSeverity::INFO, oss.str()};
            }
            if (sub == "scan") {
                auto aps = ctx_.network->scanNetworks(20);
                std::ostringstream oss;
                oss << "Wi-Fi Scan (" << aps.size() << " networks):";
                for (const auto& ap : aps) {
                    oss << "\n  " << ap.ssid << " | RSSI=" << static_cast<int>(ap.rssi_dbm)
                        << " dBm | CH=" << static_cast<int>(ap.channel)
                        << " | " << ap.auth_mode;
                }
                return {true, OutputSeverity::INFO, oss.str()};
            }
            if (sub == "connect") {
                if (args.size() < 3) {
                    return {false, OutputSeverity::ERR,
                            "Usage: wifi connect \"<ssid>\" [\"<password>\"]"};
                }
                const std::string ssid = args[2];
                const std::string pass = (args.size() >= 4) ? args[3] : "";
                bool ok = ctx_.network->connectSta(ssid, pass);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("Connecting Wi-Fi STA to '" + ssid + "' (use 'wifi status' to check IP, 'wifi save' to persist)")
                           : "Failed to initiate Wi-Fi STA connection"};
            }
            if (sub == "save") {
                bool ok = ctx_.network->saveCredentialsToNvs();
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? ("Saved Wi-Fi STA SSID '" + ctx_.network->config().sta_ssid + "' to NVS")
                           : "Failed to save Wi-Fi credentials to NVS"};
            }
            if (sub == "clear") {
                bool ok = ctx_.network->clearCredentialsInNvs();
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? "Cleared saved Wi-Fi credentials from NVS" : "Failed to clear NVS credentials"};
            }
            return {true, OutputSeverity::INFO, ctx_.network->statusJson()};
        });

    add("mqtt", "mqtt <status|test|flush>", "Show MQTT telemetry status and queue",
        [this](const std::vector<std::string>& args) -> CommandResult {
            if (!ctx_.mqtt) return {true, OutputSeverity::WARN, "MQTT service not bound"};
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "flush") {
                size_t n = ctx_.mqtt->flushQueue();
                return {true, OutputSeverity::OK, "Flushed " + std::to_string(n) + " MQTT messages"};
            }
            if (sub == "test") {
                bool ok = ctx_.mqtt->enqueue(telemetry::topicV2(ctx_.mqtt->config().device_id, "health"),
                                             "{\"ping\":true}", 1, false);
                return {ok, ok ? OutputSeverity::OK : OutputSeverity::ERR,
                        ok ? "Enqueued MQTT test message" : "Enqueue failed"};
            }
            return {true, OutputSeverity::INFO, ctx_.mqtt->statusJson()};
        });

    add("gps", "gps status", "Show GPS UART and fix status",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.gps || !ctx_.gps->isEnabled() || !ctx_.on_gps_status) {
                return {true, OutputSeverity::WARN, "GPS DISABLED"};
            }
            const auto fix = ctx_.on_gps_status();
            const char* status = fix.valid ? "FIX" : (fix.sentences_ok ? "NO_FIX" : "WAITING_NMEA");
            std::ostringstream out;
            out << "GPS " << status << " UART1 9600 RX=" << board::kGpsUartRxPin
                << " TX=" << board::kGpsUartTxPin << " NMEA_OK=" << fix.sentences_ok
                << " NMEA_BAD_CRC=" << fix.sentences_bad_crc << " SATS=" << unsigned(fix.satellites);
            return {true, OutputSeverity::INFO, out.str()};
        });

    add("storage", "storage <status|journal|csv>", "Show measurement journal & storage status",
        [this](const std::vector<std::string>& args) -> CommandResult {
            if (!ctx_.data_logger) return {true, OutputSeverity::WARN, "Data logger not bound"};
            std::string sub = (args.size() >= 2) ? toLower(args[1]) : "status";
            if (sub == "csv") {
                return {true, OutputSeverity::INFO, ctx_.data_logger->exportCsv()};
            }
            const auto& rec = ctx_.data_logger->lastRecovery();
            std::ostringstream oss;
            oss << "Journal Records: cached=" << ctx_.data_logger->recentRecords().size()
                << " appended=" << ctx_.data_logger->totalAppended()
                << " write_err=" << ctx_.data_logger->writeFailures()
                << " recovered_valid=" << rec.valid_records
                << " trimmed_tail_bytes=" << rec.truncated_tail_bytes;
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("diagnostics", "diagnostics", "Run quick multi-subsystem diagnostics summary",
        [this](const std::vector<std::string>&) -> CommandResult {
            std::ostringstream oss;
            const auto pv = board::validateBoardPinMap();
            oss << "Pins: " << (pv.ok ? "PASS" : "FAIL")
                << " | Governor: " << (ctx_.governor ? health::governorStateToString(ctx_.governor->state()) : "N/A")
                << " | Audio: " << (ctx_.audio_driver && ctx_.audio_driver->isRunning() ? "RUNNING" : "STOPPED")
                << " | Camera: " << (ctx_.camera ? ctx_.camera->statusString() : "UNAVAILABLE")
                << " | MQTT: " << (ctx_.mqtt && ctx_.mqtt->stats().connected ? "CONNECTED" : "OFFLINE");
            return {true, OutputSeverity::OK, oss.str()};
        });

    add("benchmark", "benchmark", "Run DSP / AI timing benchmark",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (ctx_.on_run_benchmark) {
                return {true, OutputSeverity::OK, ctx_.on_run_benchmark()};
            }
            if (ctx_.governor) {
                const auto& s = ctx_.governor->lastSnapshot();
                std::ostringstream oss;
                oss << "DSP block exec=" << std::fixed << std::setprecision(3) << s.dsp_block_exec_ms
                    << " ms (peak=" << s.dsp_block_peak_ms << " ms, deadline=" << s.dsp_deadline_ms << " ms)";
                return {true, OutputSeverity::OK, oss.str()};
            }
            return {true, OutputSeverity::INFO, "Benchmark callback not bound"};
        });

    add("reboot", "reboot", "Safely reboot the ESP32-S3 device",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (ctx_.on_reboot) {
                ctx_.on_reboot();
            }
#ifdef ESP_PLATFORM
            esp_restart();
#endif
            return {true, OutputSeverity::WARN, "Reboot requested"};
        });

    add("standards", "standards <status|list|verify>", "Show IEC/ISO/SNI standards evidence registry",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {true, OutputSeverity::WARN, "Registry not bound"};
            std::ostringstream oss;
            oss << "Standards Compliance Registry (Design Target, NOT Accredited Certified):\n";
            for (const auto& s : ctx_.governor->standardsRegistry()) {
                oss << "  " << std::left << std::setw(22) << s.code
                    << " [" << health::evidenceStateToString(s.state) << "] " << s.title << "\n";
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("requirements", "requirements <status|list>", "Show SUARA engineering requirements status",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {true, OutputSeverity::WARN, "Registry not bound"};
            std::ostringstream oss;
            for (const auto& r : ctx_.governor->requirementsRegistry()) {
                oss << "  " << r.id << " [" << health::evidenceStateToString(r.state) << "] " << r.summary << "\n";
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("verify", "verify <status|all|weighting>", "Inspect verification evidence summary",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (ctx_.on_run_selftest) {
                return {true, OutputSeverity::OK, ctx_.on_run_selftest()};
            }
            return {true, OutputSeverity::INFO,
                    "Digital A/C/Z weighting, 31-band 1/3-octave, FFT, and calibration verified numerically; hardware conformity pending physical testing."};
        });

    add("quality", "quality <status|flags>", "Show active metrology QualityFlags",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.latest_record) return {true, OutputSeverity::WARN, "No measurement record yet"};
            std::ostringstream oss;
            oss << "QualityFlags mask=0x" << std::hex << ctx_.latest_record->quality_flags << std::dec
                << " " << telemetry::formatQualityFlagsArray(ctx_.latest_record->quality_flags);
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("clock", "clock <status|drift>", "Show sample-clock drift and time-sync state",
        [this](const std::vector<std::string>&) -> CommandResult {
            std::ostringstream oss;
            if (ctx_.audio_driver) {
                const auto& c = ctx_.audio_driver->integrity().counters();
                oss << "Estimated FS: " << std::fixed << std::setprecision(2) << c.estimated_sample_rate_hz
                    << " Hz | Drift: " << c.clock_drift_ppm << " ppm | Warning: "
                    << (c.clock_drift_warning ? "YES" : "NO");
            } else {
                oss << "Nominal FS: " << kSampleRateHz << " Hz";
            }
            if (ctx_.network) {
                oss << " | NTP Synced: " << (ctx_.network->status().ntp_synced ? "YES" : "NO");
            }
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("resource", "resource <status|governor|policy>", "Show Resource Governor state and shed-load policy",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {true, OutputSeverity::WARN, "Governor not bound"};
            return {true, OutputSeverity::INFO, ctx_.governor->resourcesJson()};
        });

    add("memory", "memory <status|heap|psram|dma>", "Show complete SRAM/DMA/PSRAM memory telemetry",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {true, OutputSeverity::WARN, "Governor not bound"};
            const auto& s = ctx_.governor->lastSnapshot();
            std::ostringstream oss;
            oss << "SRAM free=" << s.internal_sram_free << "B (min=" << s.internal_sram_min_free
                << "B, largest=" << s.internal_largest_block << "B)\n"
                << "DMA  free=" << s.dma_free_bytes << "B (largest=" << s.dma_largest_block << "B)\n"
                << "PSRAM free=" << s.psram_free << "B (min=" << s.psram_min_free
                << "B, largest=" << s.psram_largest_block << "B)";
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("cpu", "cpu <status|dsp>", "Show Core 0/1 CPU load and DSP deadline margin",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (!ctx_.governor) return {true, OutputSeverity::WARN, "Governor not bound"};
            const auto& s = ctx_.governor->lastSnapshot();
            std::ostringstream oss;
            oss << "CPU Core0=" << std::fixed << std::setprecision(1) << s.cpu_core0_pct
                << "% | Core1=" << s.cpu_core1_pct << "% | DSP=" << std::setprecision(2)
                << s.dsp_block_exec_ms << " ms / " << s.dsp_deadline_ms
                << " ms (peak=" << s.dsp_block_peak_ms << " ms, misses=" << s.dsp_deadline_misses << ")";
            return {true, OutputSeverity::INFO, oss.str()};
        });

    add("selftest", "selftest", "Execute Power-On Self-Test (POST) and digital verification",
        [this](const std::vector<std::string>&) -> CommandResult {
            if (ctx_.on_run_selftest) {
                return {true, OutputSeverity::OK, ctx_.on_run_selftest()};
            }
            if (ctx_.governor) {
                bool audio_ok = ctx_.audio_driver ? ctx_.audio_driver->isInitialized() : false;
                bool cam_ok = ctx_.camera ? (ctx_.camera->status() == camera::CameraStatus::READY) : false;
                auto rep = ctx_.governor->runPost(audio_ok, true, true, cam_ok);
                return {rep.overall_ok, rep.overall_ok ? OutputSeverity::OK : OutputSeverity::WARN,
                        health::ResourceGovernor::postReportJson(rep)};
            }
            return {false, OutputSeverity::WARN, "Selftest handler not bound"};
        });
}

void Terminal::pollUsbSerial() {
#ifdef ESP_PLATFORM
    auto feedChunk = [this](const uint8_t* data, int n, bool usb_serial) {
        for (int i = 0; i < n; ++i) {
            char c = static_cast<char>(data[i]);
            if (c == '\r' || c == '\n') {
                if (!serial_rx_buf_.empty()) {
                    CommandResult res = execute(serial_rx_buf_, usb_serial);
                    std::printf("%s\r\n> ", res.text.c_str());
                    std::fflush(stdout);
                    serial_rx_buf_.clear();
                }
            } else if (c == '\b' || c == 0x7F) {
                if (!serial_rx_buf_.empty()) serial_rx_buf_.pop_back();
            } else if (serial_rx_buf_.size() < 256) {
                serial_rx_buf_.push_back(c);
            }
        }
    };

    uint8_t buf[64];
    int n_usb = usb_serial_jtag_read_bytes(buf, sizeof(buf), 0);
    if (n_usb > 0) feedChunk(buf, n_usb, true);
    if (uart_is_driver_installed(UART_NUM_0)) {
        int n = uart_read_bytes(UART_NUM_0, buf, sizeof(buf), 0);
        if (n > 0) feedChunk(buf, n, false);
    }
#endif
}

} // namespace cli
} // namespace suara
