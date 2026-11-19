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
        output << +*value;
    } else {
        output << "null";
    }
}

void json_names(std::ostream& output, const std::optional<std::string>& source,
                std::string_view display) {
    output << ",\"source_name\":";
    if (source) {
        json_string(output, *source);
    } else {
        output << "null";
    }
    output << ",\"display_name\":";
    json_string(output, display);
}

void write_sequences(std::ostream& output, const Asset& asset) {
    const auto range = *asset.event_data;
    output << ",\"event_data_offset\":" << range.offset << ",\"event_data_length\":" << range.length
           << ",\"sequences\":[";
    const char* separator = "";
    for (const auto& sequence : asset.sequences) {
        output << separator << "{\"index\":" << sequence.name.index;
        json_names(output, sequence.name.source_name, sequence.name.display_name);
        output << ",\"event_offset\":";
        json_number(output, sequence.event_offset);
        output << ",\"bank_id\":";
        json_number(output, sequence.bank_id);
        output << ",\"volume\":" << +sequence.volume
               << ",\"channel_priority\":" << +sequence.channel_priority
               << ",\"player_priority\":" << +sequence.player_priority
               << ",\"player_id\":" << +sequence.player_id << '}';
        separator = ",";
    }
    output << ']';
}

void write_waves(std::ostream& output, const Asset& asset) {
    output << ",\"waves\":[";
    const char* separator = "";
    for (const auto& wave : asset.waves) {
        output << separator << "{\"index\":" << wave.index << ",\"display_name\":";
        json_string(output, wave.display_name);
        output << ",\"file_offset\":" << wave.record.offset
               << ",\"file_length\":" << wave.record.length
               << ",\"encoding\":" << +wave.encoding
               << ",\"loop\":" << (wave.loop ? "true" : "false")
               << ",\"sample_rate\":" << wave.sample_rate
               << ",\"timer\":" << wave.timer
               << ",\"loop_start_words\":" << wave.loop_start_words
               << ",\"non_loop_length_words\":" << wave.non_loop_length_words << '}';
        separator = ",";
    }
    output << ']';
}

void write_metadata(std::ostream& output, const Metadata& metadata) {
    const auto* sequence_player = std::get_if<SequencePlayerInfo>(&metadata.value);
    const auto* group = std::get_if<std::vector<GroupMember>>(&metadata.value);
    output << "{\"kind\":";
    json_string(output, sequence_player ? "PLAYER" : group ? "GROUP" : "STREAM_PLAYER");
    output << ",\"index\":" << metadata.name.index;
    json_names(output, metadata.name.source_name, metadata.name.display_name);
    if (sequence_player) {
        output << ",\"max_sequences\":" << sequence_player->max_sequences
               << ",\"channel_mask\":" << sequence_player->channel_mask
               << ",\"heap_size\":" << sequence_player->heap_size;
    } else if (group) {
        output << ",\"members\":[";
        const char* separator = "";
        for (const auto& member : *group) {
            output << separator << "{\"type\":" << +member.type
                   << ",\"options\":" << member.options << ",\"id\":" << member.id << '}';
            separator = ",";
        }
        output << ']';
    } else {
        output << ",\"channels\":[";
        const char* separator = "";
        for (const auto channel : std::get<StreamPlayer>(metadata.value).channels) {
            output << separator << +channel;
            separator = ",";
        }
        output << ']';
    }
    output << '}';
}

}

void write_catalog_json(std::ostream& output, const Catalog& catalog) {
    output << "{\"schema_version\":1,\"assets\":[";
    const char* separator = "\n";
    for (const auto& asset : catalog.assets) {
        output << separator << "  {\"kind\":";
        json_string(output, kind_name(asset.kind));
        output << ",\"index\":" << asset.index << ",\"file_id\":" << asset.file_id
               << ",\"file_offset\":" << asset.file.offset << ",\"file_length\":" << asset.file.length;
        json_names(output, asset.source_name, asset.display_name);
        if (asset.player_id) {
            output << ",\"player_id\":" << +*asset.player_id;
        }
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
        } else if (asset.kind == AssetKind::sequence_archive) {
            write_sequences(output, asset);
        } else if (asset.kind == AssetKind::wave_archive) {
            write_waves(output, asset);
        }
        output << '}';
        separator = ",\n";
    }

    output << "\n],\"metadata\":[";
    separator = "\n";
    for (const auto& metadata : catalog.metadata) {
        output << separator << "  ";
        write_metadata(output, metadata);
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
