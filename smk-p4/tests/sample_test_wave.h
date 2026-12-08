#pragma once
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace sample_test {

inline void le(FILE* file, uint32_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) std::fputc(int(value >> (i * 8) & 255), file);
}

inline void wave(const char* folder, const char* name, const std::vector<int16_t>& samples) {
    char path[350];
    std::snprintf(path, sizeof path, "%s/%s.wav", folder, name);
    auto* file = std::fopen(path, "wb");
    assert(file);
    const auto bytes = uint32_t(samples.size() * 2);
    std::fwrite("RIFF", 1, 4, file); le(file, 36 + bytes, 4);
    std::fwrite("WAVEfmt ", 1, 8, file); le(file, 16, 4); le(file, 1, 2); le(file, 2, 2);
    le(file, 48000, 4); le(file, 192000, 4); le(file, 4, 2); le(file, 16, 2);
    std::fwrite("data", 1, 4, file); le(file, bytes, 4);
    for (auto s : samples) le(file, uint16_t(s), 2);
    assert(std::fclose(file) == 0);
}

} // namespace sample_test
