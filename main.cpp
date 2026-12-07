#include "catalog_json.h"
#include "export_midi.h"
#include "export_sf2.h"
#include "piano_roll.h"
#include "playback.h"
#include "render_wav.h"
#include "sdat_catalog.h"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {

template <typename Char>
std::uint32_t read_number(const Char* argument) {
    const std::basic_string_view<Char> digits(argument);
    std::uint32_t result = 0;
    if (digits.empty()) throw std::invalid_argument("Expected a decimal integer");
    for (const auto digit : digits) {
        if (digit < '0' || digit > '9'
            || result > (std::numeric_limits<std::uint32_t>::max() - (digit - '0')) / 10) {
            throw std::invalid_argument("Expected an unsigned 32-bit decimal integer");
        }
        result = result * 10 + (digit - '0');
    }
    return result;
}

int inspect(const std::filesystem::path& archive) {
    const auto catalog = ds_studio::inspect_sdat(archive);
    ds_studio::write_catalog_json(std::cout, catalog);
    std::cout.flush();
    if (!std::cout) {
        std::cerr << "io_error: Cannot write catalog output\n";
        return 1;
    }
    return 0;
}

void report_unsupported(const ds_studio::PlaybackReport& report) {
    for (std::size_t opcode = 0; opcode < report.unsupported.size(); ++opcode) {
        if (const auto count = report.unsupported[opcode]) {
            std::cerr << "Unsupported opcode 0x" << std::hex << opcode << std::dec
                      << " encountered " << count << " time(s)\n";
        }
    }
}

template <typename Char>
int render(int argc, Char* argv[]) {
    unsigned rate = 32768;
    unsigned max_seconds = 3600;
    unsigned loops = 2;
    bool explicit_loops = false;
    std::optional<std::uint32_t> effect;
    for (int i = 5; i < argc; i += 2) {
        if (i + 1 == argc) {
            throw std::invalid_argument("Render options require a value");
        }
        const auto option = std::filesystem::path(argv[i]);
        if (option == "--rate") {
            rate = read_number(argv[i + 1]);
        } else if (option == "--max-seconds") {
            max_seconds = read_number(argv[i + 1]);
            if (!explicit_loops) loops = 0;
        } else if (option == "--loops") {
            loops = read_number(argv[i + 1]);
            if (loops == 0 || loops > 100) throw std::invalid_argument("Loop count must be between 1 and 100");
            explicit_loops = true;
        } else if (option == "--effect") {
            effect = read_number(argv[i + 1]);
        } else {
            throw std::invalid_argument("Unknown render option");
        }
    }

    const auto report = ds_studio::render_wav(argv[2], read_number(argv[3]), effect, argv[4],
                                              rate, max_seconds, loops);
    report_unsupported(report);
    if (report.missing_notes) std::cerr << "Notes with missing or unsupported instruments: " << report.missing_notes << '\n';
    if (report.rejected_notes) std::cerr << "Notes rejected by voice priority: " << report.rejected_notes << '\n';
    if (report.zero_length_notes) std::cerr << "Zero-length notes treated as held notes: " << report.zero_length_notes << '\n';

    using ds_studio::PlaybackState;
    if (report.state != PlaybackState::finished && report.state != PlaybackState::playing) {
        std::cerr << ds_studio::playback_state_name(report.state)
                  << " at track " << report.stop_track << ", sequence byte " << report.stop_offset
                  << " after " << report.frames << " frames\n";
        return 1;
    }
    std::cerr << "Rendered " << report.frames << " stereo frames at " << rate << " Hz ("
              << (report.state == PlaybackState::finished ? "sequence ended" :
                  report.loop_count_reached ? "loop count reached" : "duration limit reached")
              << ")\n";
    if (report.loop) {
        std::cerr << "Observed root-track repeat at frames " << report.loop->first_frame << " and "
                  << report.loop->repeat_frame << '\n';
    }
    return 0;
}

template <typename Char>
int midi(int argc, Char* argv[]) {
    std::optional<std::uint32_t> effect;
    std::uint32_t max_ticks = 46080;
    bool markers = true;
    for (int i = 5; i < argc; ++i) {
        const auto option = std::filesystem::path(argv[i]);
        if (option == "--no-loop-markers") {
            markers = false;
        } else if (option == "--effect" && i + 1 < argc) {
            effect = read_number(argv[++i]);
        } else if (option == "--max-ticks" && i + 1 < argc) {
            max_ticks = read_number(argv[++i]);
        } else {
            throw std::invalid_argument("Unknown MIDI option or missing option value");
        }
    }
    const auto report = ds_studio::export_midi(argv[2], read_number(argv[3]), effect, argv[4],
                                               max_ticks, markers);
    std::cerr << "Exported " << report.ticks << " ticks at 48 PPQN"
              << (report.loop_markers ? " with Duke Nukem loop markers\n" : "\n");
    report_unsupported(report.playback);
    if (report.ambiguous_loop) std::cerr << "Repeat regions do not establish one shared loop\n";
    if (report.duration_limited) std::cerr << "MIDI tick limit reached\n";
    if (report.extra_port) std::cerr << "A second MIDI port is needed for all melodic tracks\n";
    if (report.tempo_clamped) std::cerr << "A tempo exceeded the Standard MIDI File tempo range\n";
    if (report.playback.zero_length_notes) {
        std::cerr << "Zero-length SSEQ notes exported with a minimum MIDI duration of one tick\n";
    }
    return 0;
}

template <typename Char>
int roll(int argc, Char* argv[]) {
    std::optional<std::uint32_t> effect;
    for (int i = 4; i < argc; ++i) {
        if (std::filesystem::path(argv[i]) == "--effect" && i + 1 < argc) {
            effect = read_number(argv[++i]);
        } else {
            throw std::invalid_argument("Unknown roll option or missing option value");
        }
    }
    const auto roll = ds_studio::build_piano_roll(argv[2], read_number(argv[3]), effect);
    std::cout << std::setprecision(9) << "{\"seconds\":" << roll.seconds
              << ",\"loop_start\":" << roll.loop_start << ",\"loop_end\":" << roll.loop_end
              << ",\"parts\":" << roll.parts << ",\"key_low\":" << roll.key_low
              << ",\"key_high\":" << roll.key_high
              << ",\"state\":\"" << ds_studio::playback_state_name(roll.state)
              << "\",\"limited\":" << (roll.limited ? "true" : "false") << ",\"notes\":[";
    const char* separator = "";
    for (const auto& note : roll.notes) {
        std::cout << separator << '[' << note.start << ',' << note.end << ',' << note.key << ','
                  << note.part << ',' << note.velocity << ',' << (note.drum ? 1 : 0) << ']';
        separator = ",";
    }
    std::cout << "]}\n";
    std::cout.flush();
    return std::cout ? 0 : 1;
}

template <typename Char>
int play(int argc, Char* argv[]) {
    std::optional<std::uint32_t> effect;
    bool stream = false, null_device = false, repeat = false;
    unsigned seconds = 10;
    for (int i = 4; i < argc; ++i) {
        const auto option = std::filesystem::path(argv[i]);
        if (option == "--stream") {
            stream = true;
        } else if (option == "--null-device") {
            null_device = true;
        } else if (option == "--repeat") {
            repeat = true;
        } else if (option == "--effect" && i + 1 < argc) {
            effect = read_number(argv[++i]);
        } else if (option == "--seconds" && i + 1 < argc) {
            seconds = read_number(argv[++i]);
        } else {
            throw std::invalid_argument("Unknown play option or missing option value");
        }
    }
    const std::filesystem::path archive = argv[2];
    const auto index = read_number(argv[3]);
    ds_studio::Playback playback([&] {
        return stream ? ds_studio::make_stream_source(archive, index)
                      : ds_studio::make_sequence_source(archive, index, effect);
    }, null_device, 100, repeat);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (!playback.finished() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    std::cerr << (playback.finished() ? "Finished" : "Stopped") << " at " << std::fixed
              << std::setprecision(2) << playback.position() << " s on " << playback.backend() << '\n';
    if (const auto error = playback.error(); !error.empty()) {
        std::cerr << "error: " << error << '\n';
        return 1;
    }
    return 0;
}

template <typename Char>
int run(int argc, Char* argv[]) {
    try {
        if (argc >= 2) {
            const auto command = std::filesystem::path(argv[1]);
            if (argc == 4 && command == "inspect" && std::filesystem::path(argv[3]) == "--json") {
                return inspect(argv[2]);
            }
            if (argc >= 5 && command == "render") {
                return render(argc, argv);
            }
            if (argc >= 5 && command == "export-midi") {
                return midi(argc, argv);
            }
            if (argc == 5 && command == "render-stream") {
                ds_studio::render_stream_wav(argv[2], read_number(argv[3]), argv[4]);
                std::cerr << "Rendered stream\n";
                return 0;
            }
            if (argc >= 4 && command == "roll") {
                return roll(argc, argv);
            }
            if (argc >= 4 && command == "play") {
                return play(argc, argv);
            }
            if (argc == 5 && command == "export-sf2") {
                const auto report = ds_studio::export_sf2(argv[2], read_number(argv[3]), argv[4]);
                std::cerr << "Exported " << report.presets << " presets, " << report.zones
                          << " zones and " << report.samples << " samples\n";
                if (report.skipped_zones) {
                    std::cerr << "Missing or unsupported zones omitted: " << report.skipped_zones << '\n';
                }
                if (report.approximated_psg_zones) {
                    std::cerr << "PSG or noise zones exported as samples: " << report.approximated_psg_zones << '\n';
                }
                return 0;
            }
        }
        std::cerr << "Usage: ntrsnd-studio inspect <file.sdat> --json\n"
                     "       ntrsnd-studio render <file.sdat> <INFO index> <new.wav>"
                     " [--effect <SSAR entry>] [--rate <Hz>] [--loops <count>] [--max-seconds <seconds>]\n"
                     "       ntrsnd-studio export-midi <file.sdat> <INFO index> <new.mid>"
                     " [--effect <SSAR entry>] [--max-ticks <ticks>] [--no-loop-markers]\n"
                     "       ntrsnd-studio export-sf2 <file.sdat> <SBNK INFO index> <new.sf2>\n"
                     "       ntrsnd-studio render-stream <file.sdat> <STRM INFO index> <new.wav>\n"
                     "       ntrsnd-studio roll <file.sdat> <INFO index> [--effect <SSAR entry>]\n"
                     "       ntrsnd-studio play <file.sdat> <INFO index> [--stream] [--effect <SSAR entry>]"
                     " [--seconds <seconds>] [--repeat] [--null-device]\n";
        return 2;
    } catch (const ds_studio::CatalogError& error) {
        std::cerr << ds_studio::error_name(error.code()) << ": " << error.what() << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}

}

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
#else
int main(int argc, char* argv[]) {
#endif
    return run(argc, argv);
}
