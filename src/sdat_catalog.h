#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace ds_studio {

enum class AssetKind { sequence, bank, wave_archive, stream };
const char* kind_name(AssetKind kind);

enum class CatalogErrorCode { io, invalid_header, invalid_section, invalid_table,
                              invalid_record, invalid_symbol, invalid_fat };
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

struct Asset {
    AssetKind kind;
    std::uint32_t index;
    std::uint16_t file_id;
    FileRange file;
    std::optional<std::string> source_name;
    std::string display_name;
    std::optional<std::uint16_t> bank_id;
    std::array<std::optional<std::uint16_t>, 4> wave_archive_ids{};
};

struct Diagnostic {
    std::string code;
    std::string table;
    std::optional<std::uint32_t> index;
    std::optional<unsigned> slot;
    std::optional<std::uint16_t> reference;
};

struct Catalog {
    std::vector<Asset> assets;
    std::vector<Diagnostic> diagnostics;
};

Catalog inspect_sdat(const std::filesystem::path& path);

}
