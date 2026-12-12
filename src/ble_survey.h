// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <Arduino.h>
#include <vector>

namespace ble {
struct Device {
    String name;
    int dbm;
};

enum class Status { Running, Ready, Error };

bool start();
bool active();
void stop();
Status update(std::vector<Device> &devices);
}
