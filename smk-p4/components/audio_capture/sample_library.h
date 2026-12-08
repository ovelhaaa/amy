#pragma once
#include "pcm_sample.h"
#ifdef CONFIG_SMKP4_SAMPLE_G2
#include "sample_waveform.h"
#endif

namespace smk::p4::capture {

struct SampleFile {
    char name[64]{};
    bool recording = false;
};
struct Catalog {
    static constexpr unsigned kCapacity = 16;
    SampleFile files[kCapacity]{};
    unsigned count = 0, revision = 0, errors = 0;
    int error = 0;
    uint64_t operation_us = 0;
    bool checked = false, available = false, busy = false, limited = false;
};
enum class LibraryAction : uint8_t { List, Load, Recording, Fixture, Unload };
bool requestLibrary(LibraryAction action, unsigned index = 0, unsigned revision = 0);
bool readCatalog(Catalog& catalog);
#ifdef CONFIG_SMKP4_SAMPLE_G2
bool readWaveform(sample::Waveform& waveform);
#endif
bool sampleConsole(const char* line, size_t size);

int listSamples(const char* mount, Catalog& catalog);
int importSample(const char* mount, const SampleFile& file, sample::View& view);
sample::View diagnosticFixture();
void freeSample(const int16_t* pcm);

} // namespace smk::p4::capture
