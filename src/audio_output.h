#pragma once

#include <cstddef>
#include <cstdio>
#include <filesystem>

namespace ds_studio::detail {

class OutputFile {
public:
    explicit OutputFile(const std::filesystem::path& path);
    ~OutputFile();

    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;

    void write(const void* data, std::size_t bytes);
    void rewind();
    void commit();

private:
    const std::filesystem::path& path_;
    std::FILE* file_ = nullptr;
    bool complete_ = false;
};

}
