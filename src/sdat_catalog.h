#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace ds_studio {

enum class AssetKind { sequence, bank, wave_archive, stream, sequence_archive };
const char* kind_name(AssetKind kind);

enum class CatalogErrorCode { io, invalid_header, invalid_section, invalid_table,
                              invalid_record, invalid_symbol, invalid_fat, invalid_payload };
const char* error_name(CatalogErrorCode code);

class CatalogError : public std::runtime_error {
public:
    CatalogError(CatalogErrorCode code, const std::string& message);
    CatalogErrorCode code() const noexcept { return code_; }

private:
    CatalogErrorCode code_;
};

struct FileRange {
    std::uint32_t offset;
    std::uint32_t length;
};

struct NamedIndex {
    std::uint32_t index;
    std::optional<std::string> source_name;
    std::string display_name;
};

struct SequenceArchiveEntry {
    NamedIndex name;
    std::optional<std::uint32_t> event_offset;
    std::optional<std::uint16_t> bank_id;
    std::uint8_t volume;
    std::uint8_t channel_priority;
    std::uint8_t player_priority;
    std::uint8_t player_id;
};

struct Wave {
    std::uint32_t index;
    std::string display_name;
    FileRange record;
    std::uint8_t encoding;
    bool loop;
    std::uint16_t sample_rate;
    std::uint16_t timer;
    std::uint16_t loop_start_words;
    std::uint32_t non_loop_length_words;
};

struct Asset {
    AssetKind kind;
    std::uint32_t index;
    std::uint16_t file_id;
    FileRange file;
    std::optional<std::string> source_name;
    std::string display_name;
    std::optional<std::uint16_t> bank_id;
    std::array<std::optional<std::uint16_t>, 4> wave_archive_ids{};
    std::optional<std::uint8_t> player_id;
    std::optional<FileRange> event_data;
    std::vector<SequenceArchiveEntry> sequences;
    std::vector<Wave> waves;
    std::optional<std::uint8_t> volume;
    std::optional<std::uint8_t> channel_priority;
};

struct SequencePlayerInfo {
    std::uint16_t max_sequences;
    std::uint16_t channel_mask;
    std::uint32_t heap_size;
};

struct GroupMember {
    std::uint8_t type;
    std::uint16_t options;
    std::uint32_t id;
};

struct StreamPlayer {
    std::vector<std::uint8_t> channels;
};

struct Metadata {
    NamedIndex name;
    std::variant<SequencePlayerInfo, std::vector<GroupMember>, StreamPlayer> value;
};

struct Diagnostic {
    std::string code;
    std::string table;
    std::optional<std::uint32_t> index;
    std::optional<unsigned> slot;
    std::optional<std::uint32_t> reference;
};

struct Catalog {
    std::vector<Asset> assets;
    std::vector<Diagnostic> diagnostics;
    std::vector<Metadata> metadata;
};

Catalog inspect_sdat(const std::filesystem::path& path);

struct OpenSdat {
    std::vector<std::uint8_t> bytes;
    Catalog catalog;
};

OpenSdat open_sdat(const std::filesystem::path& path);

}
