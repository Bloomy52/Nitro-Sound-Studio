#include "catalog_json.h"
#include "sdat_catalog.h"

#include <ostream>
#include <string_view>

namespace ds_studio {
namespace {

void json_string(std::ostream& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output << '"';
    for (const unsigned char byte : value) {
        if (byte == '"' || byte == '\\') {
            output << '\\' << static_cast<char>(byte);
        } else if (byte < 0x20 || byte >= 0x7f) {
            // Map each original symbol byte to the corresponding Latin-1 code point.
            output << "\\u00" << hex[byte >> 4] << hex[byte & 0x0f];
        } else {
            output << static_cast<char>(byte);
        }
    }
    output << '"';
}

template <typename T>
void json_number(std::ostream& output, std::optional<T> value) {
    if (value) {
        output << *value;
    } else {
        output << "null";
    }
}

}

void write_catalog_json(std::ostream& output, const Catalog& catalog) {
    output << "{\"schema_version\":1,\"assets\":[";
    const char* separator = "\n";
    for (const auto& asset : catalog.assets) {
        output << separator << "  {\"kind\":";
        json_string(output, kind_name(asset.kind));
        output << ",\"index\":" << asset.index << ",\"file_id\":" << asset.file_id
               << ",\"file_offset\":" << asset.file.offset << ",\"file_length\":" << asset.file.length
               << ",\"source_name\":";
        if (asset.source_name) {
            json_string(output, *asset.source_name);
        } else {
            output << "null";
        }
        output << ",\"display_name\":";
        json_string(output, asset.display_name);
        if (asset.kind == AssetKind::sequence) {
            output << ",\"bank_id\":";
            json_number(output, asset.bank_id);
        } else if (asset.kind == AssetKind::bank) {
            output << ",\"wave_archive_ids\":[";
            const char* slot_separator = "";
            for (const auto id : asset.wave_archive_ids) {
                output << slot_separator;
                json_number(output, id);
                slot_separator = ",";
            }
            output << ']';
        }
        output << '}';
        separator = ",\n";
    }

    output << "\n],\"diagnostics\":[";
    separator = "\n";
    for (const auto& diagnostic : catalog.diagnostics) {
        output << separator << "  {\"code\":";
        json_string(output, diagnostic.code);
        output << ",\"table\":";
        json_string(output, diagnostic.table);
        if (diagnostic.index) {
            output << ",\"index\":" << *diagnostic.index;
        }
        if (diagnostic.slot) {
            output << ",\"slot\":" << *diagnostic.slot;
        }
        if (diagnostic.reference) {
            output << ",\"reference\":" << *diagnostic.reference;
        }
        output << '}';
        separator = ",\n";
    }
    output << "\n]}\n";
}

}
