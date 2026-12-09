#pragma once
namespace smk::p4::sample {
void beginSamplePanel(bool storage_ready, void (*panic)() = nullptr);
void serviceSamplePanel();
}
