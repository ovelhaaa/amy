#include "sample_library.h"
#include "wave_import.h"
#include "esp_heap_caps.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>

namespace smk::p4::capture {
namespace {

constexpr size_t kMaxBytes = 2880000;
constexpr size_t kPsramReserve = 4 * 1024 * 1024;
constexpr unsigned kScanLimit = 256;

bool waveName(const char* name) {
    const auto len = std::strlen(name);
    if (len < 5 || len >= sizeof(SampleFile::name) || std::strpbrk(name, "/\\:")) return false;
    const auto* ext = name + len - 4;
    return ext[0] == '.' && (ext[1] == 'w' || ext[1] == 'W') &&
           (ext[2] == 'a' || ext[2] == 'A') && (ext[3] == 'v' || ext[3] == 'V');
}

bool less(const SampleFile& a, const SampleFile& b) {
    return a.recording != b.recording ? !a.recording : std::strcmp(a.name, b.name) < 0;
}

int scan(const char* mount, bool recording, Catalog& catalog) {
    char path[96];
    std::snprintf(path, sizeof path, "%s/P4my/%s", mount, recording ? "recordings" : "samples");
    auto* directory = opendir(path);
    if (!directory) return errno == ENOENT ? 0 : errno;
    int error = 0;
    for (unsigned seen = 0;; ++seen) {
        errno = 0;
        const auto* entry = readdir(directory);
        if (!entry) { error = errno; break; }
        if (seen == kScanLimit) { error = E2BIG; break; }
        if (entry->d_type == DT_DIR || !waveName(entry->d_name)) continue;
        SampleFile file;
        std::strcpy(file.name, entry->d_name);
        file.recording = recording;
        auto* end = catalog.files + catalog.count;
        auto* at = std::lower_bound(catalog.files, end, file, less);
        if (catalog.count == Catalog::kCapacity) {
            catalog.limited = true;
            if (at == end) continue;
            --end;
        } else {
            ++catalog.count;
        }
        std::move_backward(at, end, end + 1);
        *at = file;
    }
    if (closedir(directory) && !error) error = errno;
    return error;
}

int16_t* allocate(size_t bytes) {
    const auto free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (free < kPsramReserve || bytes > free - kPsramReserve) return nullptr;
    return static_cast<int16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

} // namespace

int listSamples(const char* mount, Catalog& catalog) {
    const auto error = scan(mount, false, catalog);
    return error ? error : scan(mount, true, catalog);
}

int importSample(const char* mount, const SampleFile& file, sample::View& view) {
    if (!waveName(file.name)) return EINVAL;
    char path[128];
    std::snprintf(path, sizeof path, "%s/P4my/%s/%s", mount,
                  file.recording ? "recordings" : "samples", file.name);
    auto* input = std::fopen(path, "rb");
    if (!input) return errno;
    const auto result = sample::loadWave(input, view, kMaxBytes, allocate, freeSample);
    const int closed = std::fclose(input);
    if (result == sample::WaveError::None && !closed) {
        std::strcpy(view.name, file.name);
        return 0;
    }
    if (view.pcm) freeSample(view.pcm);
    view = {};
    switch (result) {
        case sample::WaveError::NoMemory: return ENOMEM;
        case sample::WaveError::TooLarge: return EFBIG;
        case sample::WaveError::Unsupported: return ENOTSUP;
        case sample::WaveError::Malformed: return EINVAL;
        default: return EIO;
    }
}

void freeSample(const int16_t* pcm) { heap_caps_free(const_cast<int16_t*>(pcm)); }

sample::View diagnosticFixture() {
    constexpr unsigned frames = 9600;
    auto* pcm = allocate(frames * sizeof(int16_t));
    if (!pcm) return {};
    constexpr double tau = 6.283185307179586;
    for (unsigned i = 0; i < frames; ++i) {
        const double t = double(i) / 48000;
        pcm[i] = int16_t(23000 * std::sin(tau * 261.625565 * t) * std::exp(-16 * t));
    }
    sample::View view{pcm, frames, 48000};
    std::strcpy(view.name, "C4 diagnostic");
    return view;
}

} // namespace smk::p4::capture
