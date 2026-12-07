#include "wave_export.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <io.h>
#endif

namespace smk::p4::capture {
namespace {

void putLittleEndian(uint8_t* destination, uint32_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
        destination[i] = uint8_t(value);
        value >>= 8;
    }
}

struct Reader {
    const SampleStore& store;
    TakeHandle handle;
};

size_t readTake(void* context, size_t offset, int16_t* pcm, size_t frames) {
    const auto& reader = *static_cast<Reader*>(context);
    return reader.store.read(reader.handle, offset, pcm, frames);
}

struct File {
    int fd;
    int error = 0;
};

bool writeFile(void* context, const uint8_t* bytes, size_t size) {
    auto& file = *static_cast<File*>(context);
    const auto written = ::write(file.fd, bytes, size);
    if (written >= 0 && size_t(written) == size) return true;
    file.error = written < 0 ? errno : ENOSPC;
    return false;
}

int syncFile(int fd) {
#ifdef _WIN32
    return _commit(fd);
#else
    return fsync(fd);
#endif
}

int publish(const char* staging, const char* destination) {
#if defined(ESP_PLATFORM) || defined(_WIN32)
    // FatFs f_rename and the Windows C runtime reject an existing target.
    return std::rename(staging, destination);
#else
    if (link(staging, destination) != 0) return -1;
    unlink(staging);
    return 0;
#endif
}

} // namespace

bool writeWave(const TakeInfo& take, ReadFrames read, void* reader,
               WriteBytes write, void* writer) {
    constexpr unsigned kBytesPerFrame = 2;
    constexpr unsigned kHeaderBytes = 44;
    if (!take.valid || take.channels != 1 || take.bits_per_sample != 16 ||
        !take.rate_hz || take.rate_hz > UINT32_MAX / kBytesPerFrame ||
        !take.frames || take.frames > (UINT32_MAX - 36) / kBytesPerFrame || !read || !write)
        return false;

    uint8_t header[kHeaderBytes]{};
    const auto data_bytes = uint32_t(take.frames * kBytesPerFrame);
    std::memcpy(header, "RIFF", 4);
    putLittleEndian(header + 4, 36 + data_bytes, 4);
    std::memcpy(header + 8, "WAVEfmt ", 8);
    putLittleEndian(header + 16, 16, 4); // PCM format chunk size.
    putLittleEndian(header + 20, 1, 2);  // Linear PCM.
    putLittleEndian(header + 22, take.channels, 2);
    putLittleEndian(header + 24, take.rate_hz, 4);
    putLittleEndian(header + 28, take.rate_hz * kBytesPerFrame, 4);
    putLittleEndian(header + 32, kBytesPerFrame, 2);
    putLittleEndian(header + 34, take.bits_per_sample, 2);
    std::memcpy(header + 36, "data", 4);
    putLittleEndian(header + 40, data_bytes, 4);
    if (!write(writer, header, sizeof(header))) return false;

    constexpr size_t kChunkFrames = 256;
    int16_t pcm[kChunkFrames];
    uint8_t bytes[kChunkFrames * kBytesPerFrame];
    for (size_t offset = 0; offset < take.frames;) {
        const auto frames = std::min(kChunkFrames, take.frames - offset);
        if (read(reader, offset, pcm, frames) != frames) return false;
        for (size_t i = 0; i < frames; ++i)
            putLittleEndian(bytes + i * kBytesPerFrame, uint16_t(pcm[i]), kBytesPerFrame);
        if (!write(writer, bytes, frames * kBytesPerFrame)) return false;
        offset += frames;
    }
    return true;
}

int exportWave(const char* directory, const SampleStore& store, unsigned& number) {
    number = 0;
    const auto take = store.info();
    if (!directory || !take.valid) return EINVAL;
    for (unsigned candidate = 1; candidate <= 9999; ++candidate) {
        char destination[256], staging[256];
        const auto length = std::snprintf(destination, sizeof(destination), "%s/REC_%04u.WAV", directory, candidate);
        if (length < 0 || size_t(length) >= sizeof(destination)) return ENAMETOOLONG;
        struct stat status{};
        if (stat(destination, &status) == 0) continue;
        if (errno != ENOENT) return errno;
        std::snprintf(staging, sizeof(staging), "%s/REC_%04u.TMP", directory, candidate);
        int flags = O_WRONLY | O_CREAT | O_EXCL;
#ifdef _WIN32
        flags |= O_BINARY;
#endif
        File file{open(staging, flags, 0666)};
        if (file.fd < 0) {
            if (errno == EEXIST) continue;
            return errno;
        }
        Reader reader{store, take.handle};
        int error = 0;
        if (!writeWave(take, readTake, &reader, writeFile, &file))
            error = file.error ? file.error : EIO;
        if (!error && syncFile(file.fd) != 0) error = errno;
        if (close(file.fd) != 0 && !error) error = errno;
        if (!error && publish(staging, destination) != 0) error = errno;
        if (error) {
            unlink(staging);
            return error;
        }
        number = candidate;
        return 0;
    }
    return EEXIST;
}

} // namespace smk::p4::capture
