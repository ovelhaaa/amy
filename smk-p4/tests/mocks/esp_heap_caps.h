#pragma once
#include <cstddef>
#include <cstdlib>

constexpr unsigned MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
inline unsigned mock_heap_caps = 0;
inline void* heap_caps_malloc(size_t bytes, unsigned caps) {
    mock_heap_caps = caps;
    return std::malloc(bytes);
}
inline void heap_caps_free(void* ptr) { std::free(ptr); }
