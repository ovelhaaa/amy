#pragma once

#include "sample_store.h"

namespace smk::p4::capture {

using WriteBytes = bool (*)(void*, const uint8_t*, size_t);
using ReadFrames = size_t (*)(void*, size_t, int16_t*, size_t);

bool writeWave(const TakeInfo& take, ReadFrames read, void* reader,
               WriteBytes write, void* writer);

// directory is private to the firmware's storage owner for the duration
// of the operation. Returns errno and sets number only after publication.
int exportWave(const char* directory, const SampleStore& store, unsigned& number);

} // namespace smk::p4::capture
