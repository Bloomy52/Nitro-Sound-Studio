#include "catalog_json.h"
#include "render_wav.h"
#include "sdat_catalog.h"

#include <iostream>
#include <limits>
#include <string_view>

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

template <typename Char>
int render(int argc, Char* argv[]) {
    unsigned rate = 32768;
    unsigned max_seconds = 60;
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
        } else if (option == "--effect") {
            effect = read_number(argv[i + 1]);
        } else {
            throw std::invalid_argument("Unknown render option");
        }
    }

    const auto report = ds_studio::render_wav(argv[2], read_number(argv[3]), effect, argv[4],
                                              rate, max_seconds);
    for (std::size_t opcode = 0; opcode < report.unsupported.size(); ++opcode) {
        if (const auto count = report.unsupported[opcode]) {
            std::cerr << "Unsupported opcode 0x" << std::hex << opcode << std::dec
                      << " encountered " << count << " time(s)\n";
        }
    }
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
              << (report.state == PlaybackState::finished ? "sequence ended" : "duration limit reached")
              << ")\n";
    if (report.loop) {
        std::cerr << "Observed root-track repeat at frames " << report.loop->first_frame << " and "
                  << report.loop->repeat_frame << '\n';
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
        }
        std::cerr << "Usage: ds-studio inspect <file.sdat> --json\n"
                     "       ds-studio render <file.sdat> <INFO index> <new.wav>"
                     " [--effect <SSAR entry>] [--rate <Hz>] [--max-seconds <seconds>]\n";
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
