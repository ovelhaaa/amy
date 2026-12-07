#pragma once

#include "driver/i2s_std.h"
#include "driver/i2c_master.h"

namespace smk::p4::capture {

// Called once by the standalone control task after the display and TX boot.
esp_err_t startWorker(i2c_master_bus_handle_t bus, i2s_port_t tx_port,
                      size_t internal_reserve, size_t largest_reserve);
void serviceCaptureConsole();

} // namespace smk::p4::capture
