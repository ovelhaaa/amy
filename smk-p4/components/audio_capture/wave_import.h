#pragma once
#include "pcm_sample.h"
#include <cstdio>
#include <cstring>

namespace smk::p4::sample {

enum class WaveError { None, Io, Malformed, Unsupported, TooLarge, NoMemory };
inline WaveError loadWave(FILE* file, View& view, size_t max_bytes, int16_t* (*allocate)(size_t),
                          void (*release)(const int16_t*)) {
    if (!file || !allocate || !release || std::fseek(file, 0, SEEK_END)) return WaveError::Io;
    const long length = std::ftell(file);
    if (length < 0 || std::fseek(file, 0, SEEK_SET)) return WaveError::Io;
    const auto le = [](const uint8_t* p) {
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    };
    const auto u16 = [](const uint8_t* p) { return unsigned(p[0]) | unsigned(p[1]) << 8; };
    uint8_t header[12];
    if (length < long(sizeof header)) return WaveError::Malformed;
    if (std::fread(header, 1, sizeof header, file) != sizeof header) return WaveError::Io;
    if (std::memcmp(header, "RIFF", 4) || std::memcmp(header + 8, "WAVE", 4))
        return WaveError::Unsupported;
    const uint64_t limit = uint64_t(le(header + 4)) + 8;
    if (limit < 12 || limit > uint64_t(length)) return WaveError::Malformed;
    uint32_t rate = 0, bytes = 0;
    unsigned channels = 0, align = 0;
    long data = 0;
    bool format = false;
    uint64_t offset = sizeof header;
    for (unsigned chunks = 0; offset < limit; ++chunks) {
        if (chunks == 1024 || limit - offset < 8) return WaveError::Malformed;
        uint8_t chunk[8];
        if (std::fseek(file, long(offset), SEEK_SET) ||
            std::fread(chunk, 1, 8, file) != 8) return WaveError::Io;
        const auto size = le(chunk + 4);
        offset += 8;
        const auto next = offset + size + (size & 1u);
        if (next > limit) return WaveError::Malformed;
        if (!std::memcmp(chunk, "fmt ", 4)) {
            uint8_t fmt[16];
            if (format || size < sizeof fmt) return WaveError::Malformed;
            if (std::fread(fmt, 1, sizeof fmt, file) != sizeof fmt) return WaveError::Io;
            channels = u16(fmt + 2);
            rate = le(fmt + 4);
            align = u16(fmt + 12);
            if (u16(fmt) != 1 || u16(fmt + 14) != 16 || (channels != 1 && channels != 2) ||
                rate < 8000 || rate > 96000) return WaveError::Unsupported;
            if (align != channels * 2 || le(fmt + 8) != rate * align) return WaveError::Malformed;
            format = true;
        } else if (!std::memcmp(chunk, "data", 4)) {
            if (data) return WaveError::Malformed;
            data = long(offset);
            bytes = size;
        }
        offset = next;
    }
    if (!format || !data || !bytes || bytes % align) return WaveError::Malformed;
    if (bytes > max_bytes) return WaveError::TooLarge;
    if (std::fseek(file, data, SEEK_SET)) return WaveError::Io;
    auto* pcm = allocate(bytes);
    if (!pcm) return WaveError::NoMemory;
    uint8_t block[512];
    uint32_t peak = 0;
    uint64_t squares = 0;
    for (size_t i = 0; i < bytes;) {
        const size_t count = std::min(sizeof block, size_t(bytes) - i);
        if (std::fread(block, 1, count, file) != count) {
            release(pcm);
            return WaveError::Io;
        }
        for (size_t j = 0; j < count; j += 2) {
            const int32_t n = int32_t(u16(block + j));
            const auto value = n > INT16_MAX ? n - 65536 : n;
            pcm[(i + j) / 2] = int16_t(value);
            peak = std::max(peak, uint32_t(value < 0 ? -value : value));
            squares += uint64_t(value * value);
        }
        i += count;
    }
    view.pcm = pcm;
    view.frames = bytes / align;
    view.rate = rate;
    view.channels = uint8_t(channels);
    view.origin = Origin::File;
    view.peak = peak;
    view.rms = float(std::sqrt(double(squares) / (bytes / 2)));
    return WaveError::None;
}

} // namespace smk::p4::sample
