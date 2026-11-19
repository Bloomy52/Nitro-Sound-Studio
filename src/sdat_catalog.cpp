// INFO record layouts and the INFO/FAT table walks are adapted from sdatxtract
// src/sdat.cpp and src/sdat.hpp, revision 792cc11ace54f02f466ca27a4a98db16d390b4ad.
// Copyright 2018 Oreo639. See sdatxtract-LICENSE.md.
#include "sdat_catalog.h"

#include <algorithm>
#include <fstream>
#include <limits>
#include <string_view>
#include <utility>

namespace ds_studio {
namespace {

using Bytes = std::vector<std::uint8_t>;

struct Block {
    std::size_t offset;
    std::size_t size;

    bool contains(std::size_t at, std::size_t length) const {
        return at <= size && length <= size - at;
    }
};

[[noreturn]] void fail(CatalogErrorCode code, const char* message, std::size_t offset) {
    throw CatalogError(code, std::string(message) + " at byte " + std::to_string(offset));
}

class Reader {
public:
    explicit Reader(const Bytes& bytes) : bytes_(bytes) {}

    std::uint16_t u16(std::size_t at) const {
        return static_cast<std::uint16_t>(bytes_[at] | (bytes_[at + 1] << 8));
    }

    std::uint32_t u32(std::size_t at) const {
        return u16(at) | (static_cast<std::uint32_t>(u16(at + 2)) << 16);
    }

    bool tag(std::size_t at, std::string_view value) const {
        return std::equal(value.begin(), value.end(), bytes_.data() + at);
    }

    std::optional<std::string> symbol(Block block, std::size_t offset) const {
        if (offset == 0) {
            return std::nullopt;
        }
        if (offset < 40 || !block.contains(offset, 1)) {
            fail(CatalogErrorCode::invalid_symbol, "SYMB string outside section", block.offset);
        }
        const auto* begin = bytes_.data() + block.offset + offset;
        const auto* end = bytes_.data() + block.offset + block.size;
        const auto* terminator = std::find(begin, end, 0);
        if (terminator == end) {
            fail(CatalogErrorCode::invalid_symbol, "Unterminated SYMB string", block.offset + offset);
        }
        return std::string(begin, terminator);
    }

private:
    const Bytes& bytes_;
};

struct Table {
    std::size_t entries = 0;
    std::uint32_t count = 0;
};

struct AssetTable {
    unsigned slot;
    AssetKind kind;
    unsigned record_size;
};

constexpr std::array<AssetTable, 4> supported{{
    {0, AssetKind::sequence, 10}, {2, AssetKind::bank, 12},
    {3, AssetKind::wave_archive, 4}, {7, AssetKind::stream, 8}
}};
constexpr std::array<const char*, 8> table_names{
    "SSEQ", "SSAR", "SBNK", "SWAR", "PLAYER", "GROUP", "STREAM_PLAYER", "STRM"
};

Block read_section(const Reader& reader, Block archive, unsigned slot,
                   std::string_view tag, std::size_t minimum) {
    const std::size_t entry = 16 + 8 * slot;
    const Block block{reader.u32(entry), reader.u32(entry + 4)};
    if (slot == 0 && block.offset == 0 && block.size == 0) {
        return block;
    }
    if (block.offset < 64 || block.size < minimum || !archive.contains(block.offset, block.size)
        || !reader.tag(block.offset, tag)) {
        fail(CatalogErrorCode::invalid_section, "Missing or invalid SDAT section", entry);
    }

    const auto internal_size = reader.u32(block.offset + 4);
    // A SYMB section can report its unpadded size in the section directory.
    // Some writers store the aligned size in the SYMB block header.
    const auto size_difference = block.size > internal_size ? block.size - internal_size
                                                           : internal_size - block.size;
    if (internal_size < minimum || (slot == 0 ? size_difference > 3 : size_difference != 0)
        || !archive.contains(block.offset, internal_size)) {
        fail(CatalogErrorCode::invalid_section, "Inconsistent SDAT section size", block.offset + 4);
    }
    return {block.offset, std::min<std::size_t>(block.size, internal_size)};
}

Table read_table(const Reader& reader, Block block, unsigned slot, unsigned stride = 4) {
    const auto directory_entry = block.offset + 8 + 4 * slot;
    const auto offset = reader.u32(directory_entry);
    if (offset == 0) {
        return {};
    }
    if (offset < 40 || !block.contains(offset, 4)) {
        fail(CatalogErrorCode::invalid_table, "Table outside section", directory_entry);
    }
    const auto count = reader.u32(block.offset + offset);
    if (count > (block.size - offset - 4) / stride) {
        fail(CatalogErrorCode::invalid_table, "Table count exceeds section", block.offset + offset);
    }
    return {block.offset + offset + 4, count};
}

std::vector<FileRange> read_fat(const Reader& reader, Block fat, Block file) {
    const auto count = reader.u32(fat.offset + 8);
    if (count > (fat.size - 12) / 16) {
        fail(CatalogErrorCode::invalid_fat, "FAT count exceeds section", fat.offset + 8);
    }

    std::vector<FileRange> ranges;
    ranges.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto entry = fat.offset + 12 + 16 * i;
        const FileRange range{reader.u32(entry), reader.u32(entry + 4)};
        // Empty FAT records are used for unused file IDs.
        if ((range.offset != 0 || range.length != 0)
            && (range.offset < file.offset + 12
                || !file.contains(range.offset - file.offset, range.length))) {
            fail(CatalogErrorCode::invalid_fat, "FAT payload outside FILE section", entry);
        }
        ranges.push_back(range);
    }
    return ranges;
}

std::optional<std::uint16_t> reference_id(std::uint16_t value) {
    if (value == 0xffff) {
        return std::nullopt;
    }
    return value;
}

void read_assets(Catalog& catalog, const Reader& reader, Block info, Block symb,
                 const std::vector<FileRange>& files, AssetTable type, Table table) {
    const auto names = symb.size == 0 ? Table{} : read_table(reader, symb, type.slot);
    for (std::uint32_t i = 0; i < table.count; ++i) {
        const auto pointer = table.entries + 4 * static_cast<std::size_t>(i);
        const auto offset = reader.u32(pointer);
        if (offset == 0) {
            continue;
        }
        if (offset < 40 || !info.contains(offset, type.record_size)) {
            fail(CatalogErrorCode::invalid_record, "INFO record outside section", pointer);
        }
        const auto record = info.offset + offset;
        const auto id = reader.u16(record);
        if (id == 0xffff) {
            continue;
        }
        if (id >= files.size() || files[id].offset == 0) {
            fail(CatalogErrorCode::invalid_fat, "INFO record references missing FAT file", record);
        }

        Asset asset{type.kind, i, id, files[id], {}, {}, {}, {}};
        if (i < names.count) {
            asset.source_name = reader.symbol(symb, reader.u32(names.entries + 4 * static_cast<std::size_t>(i)));
        }
        if (asset.source_name && !asset.source_name->empty()) {
            asset.display_name = *asset.source_name;
        } else {
            const auto number = std::to_string(i);
            asset.display_name = std::string(kind_name(type.kind)) + "_"
                + std::string(number.size() < 4 ? 4 - number.size() : 0, '0') + number;
        }
        if (type.kind == AssetKind::sequence) {
            asset.bank_id = reference_id(reader.u16(record + 4));
        } else if (type.kind == AssetKind::bank) {
            for (std::size_t slot = 0; slot < asset.wave_archive_ids.size(); ++slot) {
                asset.wave_archive_ids[slot] = reference_id(reader.u16(record + 4 + slot * 2));
            }
        }
        catalog.assets.push_back(std::move(asset));
    }
}

void diagnose_links(Catalog& catalog, const std::array<Table, 8>& tables) {
    std::vector<bool> banks(tables[2].count);
    std::vector<bool> waves(tables[3].count);
    for (const auto& asset : catalog.assets) {
        if (asset.kind == AssetKind::bank) {
            banks[asset.index] = true;
        } else if (asset.kind == AssetKind::wave_archive) {
            waves[asset.index] = true;
        }
    }

    for (const auto& asset : catalog.assets) {
        if (asset.bank_id && (*asset.bank_id >= banks.size() || !banks[*asset.bank_id])) {
            catalog.diagnostics.push_back({"dangling_bank", "SSEQ", asset.index, {}, asset.bank_id});
        }
        for (unsigned slot = 0; slot < asset.wave_archive_ids.size(); ++slot) {
            const auto wave = asset.wave_archive_ids[slot];
            if (wave && (*wave >= waves.size() || !waves[*wave])) {
                catalog.diagnostics.push_back({"dangling_wave_archive", "SBNK", asset.index, slot, wave});
            }
        }
    }
}

Catalog parse(const Bytes& bytes) {
    const Reader reader(bytes);
    const Block archive{0, bytes.size()};
    if (bytes.size() < 64 || !reader.tag(0, "SDAT") || reader.u16(4) != 0xfeff
        || reader.u16(6) != 0x100 || reader.u32(8) != bytes.size() || reader.u16(12) != 64) {
        fail(CatalogErrorCode::invalid_header, "Invalid Nitro SDAT header", 0);
    }

    const auto symb = read_section(reader, archive, 0, "SYMB", 40);
    const auto info = read_section(reader, archive, 1, "INFO", 40);
    const auto fat = read_section(reader, archive, 2, "FAT ", 12);
    const auto file = read_section(reader, archive, 3, "FILE", 12);
    if (reader.u16(14) != (symb.size == 0 ? 3 : 4)) {
        fail(CatalogErrorCode::invalid_header, "Unexpected SDAT section count", 14);
    }
    const auto symb_extent = symb.size == 0 ? 0
        : std::max(reader.u32(20), reader.u32(symb.offset + 4));
    std::array<Block, 4> blocks{{{symb.offset, symb_extent}, info, fat, file}};
    std::sort(blocks.begin(), blocks.end(), [](Block a, Block b) { return a.offset < b.offset; });
    std::size_t end = 0;
    for (const auto block : blocks) {
        if (block.offset < end) {
            fail(CatalogErrorCode::invalid_section, "Overlapping SDAT sections", block.offset);
        }
        end = block.offset + block.size;
    }

    const auto files = read_fat(reader, fat, file);
    std::array<Table, 8> tables{};
    for (unsigned slot = 0; slot < tables.size(); ++slot) {
        tables[slot] = read_table(reader, info, slot);
    }

    Catalog catalog;
    for (const auto type : supported) {
        read_assets(catalog, reader, info, symb, files, type, tables[type.slot]);
    }
    for (const unsigned slot : {1u, 4u, 5u, 6u}) {
        const auto table = tables[slot];
        bool populated = false;
        for (std::size_t i = 0; i < table.count; ++i) {
            const auto pointer = table.entries + 4 * i;
            const auto offset = reader.u32(pointer);
            if (offset != 0) {
                if (offset < 40 || !info.contains(offset, 4)) {
                    fail(CatalogErrorCode::invalid_record, "INFO record outside section", pointer);
                }
                populated = true;
            }
        }
        if (populated) {
            catalog.diagnostics.push_back({"unsupported_table", table_names[slot], {}, {}, {}});
        }
    }
    diagnose_links(catalog, tables);
    return catalog;
}

}

const char* kind_name(AssetKind kind) {
    switch (kind) {
    case AssetKind::sequence: return "SSEQ";
    case AssetKind::bank: return "SBNK";
    case AssetKind::wave_archive: return "SWAR";
    case AssetKind::stream: return "STRM";
    }
    return "unknown";
}

const char* error_name(CatalogErrorCode code) {
    switch (code) {
    case CatalogErrorCode::io: return "io_error";
    case CatalogErrorCode::invalid_header: return "invalid_header";
    case CatalogErrorCode::invalid_section: return "invalid_section";
    case CatalogErrorCode::invalid_table: return "invalid_table";
    case CatalogErrorCode::invalid_record: return "invalid_record";
    case CatalogErrorCode::invalid_symbol: return "invalid_symbol";
    case CatalogErrorCode::invalid_fat: return "invalid_fat";
    }
    return "unknown_error";
}

CatalogError::CatalogError(CatalogErrorCode code, const std::string& message)
    : std::runtime_error(message), code_(code) {}

Catalog inspect_sdat(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = input ? static_cast<std::streamoff>(input.tellg()) : -1;
    if (length < 0 || static_cast<std::uintmax_t>(length) > std::numeric_limits<std::uint32_t>::max()
        || length > std::numeric_limits<std::streamsize>::max()) {
        throw CatalogError(CatalogErrorCode::io, "Cannot open or size SDAT input");
    }
    Bytes bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    if (!input || (!bytes.empty() && !input.read(reinterpret_cast<char*>(bytes.data()), length))) {
        throw CatalogError(CatalogErrorCode::io, "Cannot read SDAT input");
    }
    return parse(bytes);
}

}
