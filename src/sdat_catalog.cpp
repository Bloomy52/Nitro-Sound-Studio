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

    std::uint8_t u8(std::size_t at) const { return bytes_[at]; }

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

constexpr std::array<AssetTable, 5> supported{{
    {0, AssetKind::sequence, 10}, {2, AssetKind::bank, 12},
    {3, AssetKind::wave_archive, 4}, {7, AssetKind::stream, 8},
    {1, AssetKind::sequence_archive, 4}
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

Table read_table_at(const Reader& reader, Block block, std::size_t directory_entry,
                    unsigned stride = 4) {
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

Table read_table(const Reader& reader, Block block, unsigned slot, unsigned stride = 4) {
    return read_table_at(reader, block, block.offset + 8 + 4 * slot, stride);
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

std::string fallback_name(std::string_view prefix, std::uint32_t index) {
    const auto number = std::to_string(index);
    return std::string(prefix) + "_" + std::string(number.size() < 4 ? 4 - number.size() : 0, '0')
        + number;
}

NamedIndex read_name(const Reader& reader, Block symb, Table names, std::uint32_t index,
                     std::string_view prefix, unsigned stride = 4) {
    auto source = index < names.count
        ? reader.symbol(symb, reader.u32(names.entries + stride * static_cast<std::size_t>(index)))
        : std::nullopt;
    auto display = source && !source->empty() ? *source : fallback_name(prefix, index);
    return {index, std::move(source), std::move(display)};
}

class InfoRecords {
public:
    InfoRecords(const Reader& reader, Block info, const std::array<Table, 8>& tables)
        : reader_(reader), info_(info) {
        std::vector<Block> lists;
        for (const auto table : tables) {
            if (table.entries != 0) {
                lists.push_back({table.entries - 4, 4 + 4 * static_cast<std::size_t>(table.count)});
            }
        }
        std::sort(lists.begin(), lists.end(), [](Block a, Block b) { return a.offset < b.offset; });
        for (std::size_t i = 0; i < lists.size(); ++i) {
            if (i > 0 && lists[i].offset < lists[i - 1].offset + lists[i - 1].size) {
                // Two unused slots can point to the same empty table.
                if (lists[i].offset != lists[i - 1].offset || lists[i].size != 4) {
                    fail(CatalogErrorCode::invalid_table, "Overlapping INFO tables", lists[i].offset);
                }
            }
            boundaries_.push_back(lists[i].offset);
        }
        boundaries_.push_back(info.offset + info.size);
        for (const auto table : tables) {
            for (std::size_t i = 0; i < table.count; ++i) {
                const auto pointer = table.entries + 4 * i;
                const auto offset = reader.u32(pointer);
                if (offset == 0) {
                    continue;
                }
                if (offset < 40 || !info.contains(offset, 1)) {
                    fail(CatalogErrorCode::invalid_record, "INFO record outside section", pointer);
                }
                const auto record = info.offset + offset;
                for (const auto list : lists) {
                    if (record >= list.offset && record - list.offset < list.size) {
                        fail(CatalogErrorCode::invalid_record, "INFO record overlaps table", pointer);
                    }
                }
                boundaries_.push_back(record);
            }
        }
        std::sort(boundaries_.begin(), boundaries_.end());
    }

    Block get(Table table, std::uint32_t index, std::size_t minimum) const {
        const auto pointer = table.entries + 4 * static_cast<std::size_t>(index);
        const auto offset = reader_.u32(pointer);
        if (offset == 0) {
            return {};
        }
        const auto start = info_.offset + offset;
        const auto end = *std::upper_bound(boundaries_.begin(), boundaries_.end(), start);
        if (end - start < minimum) {
            fail(CatalogErrorCode::invalid_record, "Truncated INFO record", pointer);
        }
        return {start, end - start};
    }

private:
    const Reader& reader_;
    Block info_;
    std::vector<std::size_t> boundaries_;
};

Block payload_data(const Reader& reader, const Asset& asset, std::size_t minimum) {
    const Block file{asset.file.offset, asset.file.length};
    const auto start = file.offset;
    if (file.size < minimum || !reader.tag(start, kind_name(asset.kind))
        || reader.u16(start + 4) != 0xfeff || reader.u16(start + 6) != 0x100
        || reader.u16(start + 12) != 16 || reader.u16(start + 14) != 1
        || !reader.tag(start + 16, "DATA")) {
        fail(CatalogErrorCode::invalid_payload, "Invalid SSAR or SWAR header", start);
    }
    const auto size = reader.u32(start + 8);
    if (size < minimum || size > file.size || reader.u32(start + 20) != size - 16) {
        fail(CatalogErrorCode::invalid_payload, "Invalid SSAR or SWAR DATA size", start + 20);
    }
    return {start, size};
}

void read_ssar(Asset& asset, const Reader& reader, Block symb, Table names) {
    const auto file = payload_data(reader, asset, 32);
    const auto blob_offset = reader.u32(file.offset + 24);
    const auto count = reader.u32(file.offset + 28);
    if (blob_offset < 32 || blob_offset > file.size || count > (blob_offset - 32) / 12) {
        fail(CatalogErrorCode::invalid_payload, "SSAR entries overlap or exceed event data", file.offset + 24);
    }
    const auto subnames = asset.index < names.count
        ? read_table_at(reader, symb, names.entries + 8 * static_cast<std::size_t>(asset.index) + 4)
        : Table{};
    asset.event_data = FileRange{asset.file.offset + blob_offset,
                                 static_cast<std::uint32_t>(file.size - blob_offset)};
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto record = file.offset + 32 + 12 * static_cast<std::size_t>(i);
        const auto offset = reader.u32(record);
        std::optional<std::uint32_t> event_offset;
        if (offset != 0xffffffff) {
            if (offset >= asset.event_data->length) {
                fail(CatalogErrorCode::invalid_payload, "SSAR entry outside event data", record);
            }
            event_offset = offset;
        }
        asset.sequences.push_back({read_name(reader, symb, subnames, i, "SFX"), event_offset,
            reference_id(reader.u16(record + 4)), reader.u8(record + 6), reader.u8(record + 7),
            reader.u8(record + 8), reader.u8(record + 9)});
    }
}

void read_swar(Catalog& catalog, Asset& asset, const Reader& reader) {
    const auto file = payload_data(reader, asset, 60);
    const auto count = reader.u32(file.offset + 56);
    if (count > (file.size - 60) / 4) {
        fail(CatalogErrorCode::invalid_payload, "SWAR wave table exceeds DATA", file.offset + 56);
    }
    const auto table_end = 60 + 4 * static_cast<std::size_t>(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto pointer = file.offset + 60 + 4 * static_cast<std::size_t>(i);
        const auto offset = reader.u32(pointer);
        const auto end = i + 1 < count ? reader.u32(pointer + 4) : file.size;
        if (offset < table_end || end > file.size || end < offset || end - offset < 12) {
            fail(CatalogErrorCode::invalid_payload, "Invalid SWAR wave range", pointer);
        }
        const auto record = file.offset + offset;
        const auto loop_words = reader.u16(record + 6);
        const auto length_words = reader.u32(record + 8);
        if (static_cast<std::uint64_t>(loop_words) + length_words > (end - offset - 12) / 4) {
            fail(CatalogErrorCode::invalid_payload, "SWAV sample length exceeds wave range", record + 8);
        }
        const auto encoding = reader.u8(record);
        if (encoding > 2) {
            catalog.diagnostics.push_back({"unknown_wave_encoding", "SWAR", asset.index, i, encoding});
        }
        asset.waves.push_back({i, fallback_name("SWAV", i),
            {static_cast<std::uint32_t>(record), static_cast<std::uint32_t>(end - offset)},
            encoding, reader.u8(record + 1) != 0, reader.u16(record + 2), reader.u16(record + 4),
            loop_words, length_words});
    }
}

void read_assets(Catalog& catalog, const Reader& reader, const InfoRecords& info, Block symb,
                 const std::vector<FileRange>& files, AssetTable type, Table table) {
    const unsigned name_stride = type.kind == AssetKind::sequence_archive ? 8 : 4;
    const auto names = symb.size == 0 ? Table{} : read_table(reader, symb, type.slot, name_stride);
    for (std::uint32_t i = 0; i < table.count; ++i) {
        const auto entry = info.get(table, i, type.record_size);
        if (entry.size == 0) {
            continue;
        }
        const auto record = entry.offset;
        const auto id = reader.u16(record);
        if (id == 0xffff) {
            continue;
        }
        if (id >= files.size() || files[id].offset == 0) {
            fail(CatalogErrorCode::invalid_fat, "INFO record references missing FAT file", record);
        }

        auto name = read_name(reader, symb, names, i, kind_name(type.kind), name_stride);
        Asset asset{type.kind, i, id, files[id], std::move(name.source_name),
            std::move(name.display_name), {}, {}, {}, {}, {}, {}, {}, {}};
        if (type.kind == AssetKind::sequence) {
            asset.bank_id = reference_id(reader.u16(record + 4));
            asset.volume = reader.u8(record + 6);
            asset.channel_priority = reader.u8(record + 7);
            asset.player_id = reader.u8(record + 9);
        } else if (type.kind == AssetKind::stream) {
            asset.player_id = reader.u8(record + 6);
        } else if (type.kind == AssetKind::bank) {
            for (std::size_t slot = 0; slot < asset.wave_archive_ids.size(); ++slot) {
                asset.wave_archive_ids[slot] = reference_id(reader.u16(record + 4 + slot * 2));
            }
        } else if (type.kind == AssetKind::sequence_archive) {
            read_ssar(asset, reader, symb, names);
        } else if (type.kind == AssetKind::wave_archive) {
            read_swar(catalog, asset, reader);
        }
        catalog.assets.push_back(std::move(asset));
    }
}

void read_metadata(Catalog& catalog, const Reader& reader, const InfoRecords& info, Block symb,
                   const std::array<Table, 8>& tables) {
    for (const unsigned slot : {4u, 5u, 6u}) {
        const auto table = tables[slot];
        const auto names = symb.size == 0 ? Table{} : read_table(reader, symb, slot);
        const unsigned minimum = slot == 4 ? 8 : slot == 5 ? 4 : 1;
        for (std::uint32_t i = 0; i < table.count; ++i) {
            const auto entry = info.get(table, i, minimum);
            if (entry.size == 0) {
                continue;
            }
            auto name = read_name(reader, symb, names, i, table_names[slot]);
            const auto pos = entry.offset;
            if (slot == 4) {
                catalog.metadata.push_back({std::move(name),
                    SequencePlayerInfo{reader.u16(pos), reader.u16(pos + 2), reader.u32(pos + 4)}});
            } else if (slot == 5) {
                const auto count = reader.u32(pos);
                if (count > (entry.size - 4) / 8) {
                    fail(CatalogErrorCode::invalid_record, "GROUP member list exceeds INFO record", pos);
                }
                std::vector<GroupMember> members;
                for (std::uint32_t j = 0; j < count; ++j) {
                    const auto member = pos + 4 + 8 * static_cast<std::size_t>(j);
                    const auto type = reader.u8(member);
                    if (type > 3) {
                        catalog.diagnostics.push_back({"unknown_group_member_type", "GROUP", i, j, type});
                    }
                    members.push_back({type, reader.u16(member + 1), reader.u32(member + 4)});
                }
                catalog.metadata.push_back({std::move(name), std::move(members)});
            } else {
                const auto count = reader.u8(pos);
                if (count > 16 || !entry.contains(1, count)) {
                    fail(CatalogErrorCode::invalid_record, "Invalid STREAM_PLAYER channel list", pos);
                }
                StreamPlayer player;
                for (unsigned j = 0; j < count; ++j) {
                    player.channels.push_back(reader.u8(pos + 1 + j));
                }
                catalog.metadata.push_back({std::move(name), std::move(player)});
            }
        }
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
        for (const auto& sequence : asset.sequences) {
            const auto bank = sequence.bank_id;
            if (sequence.event_offset && bank && (*bank >= banks.size() || !banks[*bank])) {
                catalog.diagnostics.push_back({"dangling_bank", "SSAR", asset.index, sequence.name.index, bank});
            }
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

    const InfoRecords records(reader, info, tables);
    Catalog catalog;
    for (const auto type : supported) {
        read_assets(catalog, reader, records, symb, files, type, tables[type.slot]);
    }
    read_metadata(catalog, reader, records, symb, tables);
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
    case AssetKind::sequence_archive: return "SSAR";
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
    case CatalogErrorCode::invalid_payload: return "invalid_payload";
    }
    return "unknown_error";
}

CatalogError::CatalogError(CatalogErrorCode code, const std::string& message)
    : std::runtime_error(message), code_(code) {}

OpenSdat open_sdat(const std::filesystem::path& path) {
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
    auto catalog = parse(bytes);
    return {std::move(bytes), std::move(catalog)};
}

Catalog inspect_sdat(const std::filesystem::path& path) {
    return open_sdat(path).catalog;
}

}
