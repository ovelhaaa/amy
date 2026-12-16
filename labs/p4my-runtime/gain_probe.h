#pragma once
#include "api.h"
#include <iosfwd>

extern "C" P4myStatus p4my_gain_bypass_fx();
extern "C" void amy_gain_probe(unsigned stage, unsigned channel, double sample,
                               unsigned shaped, unsigned hard, unsigned rail);
void reset_gain_probe();
void write_gain_report(std::ostream& output, int max_active, int runtime_rails, int oom);
