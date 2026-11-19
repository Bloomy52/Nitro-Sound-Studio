#include "audio_output.h"

#include <stdexcept>
#include <system_error>

namespace ds_studio::detail {

OutputFile::OutputFile(const std::filesystem::path& path) : path_(path) {
#ifdef _WIN32
    file_ = _wfopen(path.c_str(), L"wbx");
#else
    file_ = std::fopen(path.c_str(), "wbx");
#endif
    if (!file_) throw std::runtime_error("Cannot create output. Choose a new writable path.");
}

OutputFile::~OutputFile() {
    if (file_) std::fclose(file_);
    if (!complete_) {
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }
}

void OutputFile::write(const void* data, std::size_t bytes) {
    if (bytes && std::fwrite(data, 1, bytes, file_) != bytes) {
        throw std::runtime_error("Cannot write output file");
    }
}

void OutputFile::rewind() {
    if (std::fseek(file_, 0, SEEK_SET) != 0) throw std::runtime_error("Cannot seek in output file");
}

void OutputFile::commit() {
    const auto result = std::fclose(file_);
    file_ = nullptr;
    if (result != 0) throw std::runtime_error("Cannot finish output file");
    complete_ = true;
}

}
