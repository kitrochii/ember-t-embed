// SPDX-License-Identifier: AGPL-3.0-only
#include "ble_survey.h"

#include <NimBLEDevice.h>
#include <algorithm>
#include <atomic>

namespace {
constexpr uint32_t durationMs = 4000;
constexpr uint8_t resultLimit = 32;
std::atomic<bool> done{false};
NimBLEScan *scanner = nullptr;
uint32_t started = 0;

class Callbacks : public NimBLEScanCallbacks {
    void onScanEnd(const NimBLEScanResults &, int) override {
        done.store(true, std::memory_order_release);
    }
};
Callbacks callbacks;
}

namespace ble {
bool active() { return scanner != nullptr; }

bool start() {
    stop();
    if (!NimBLEDevice::init("")) return false;
    scanner = NimBLEDevice::getScan();
    scanner->setScanCallbacks(&callbacks, false);
    scanner->setActiveScan(false);
    scanner->setMaxResults(resultLimit);
    done.store(false, std::memory_order_relaxed);
    started = millis();
    if (scanner->start(durationMs)) return true;
    stop();
    return false;
}

void stop() {
    if (!scanner) return;
    scanner->stop();
    NimBLEDevice::deinit(true);
    scanner = nullptr;
}

Status update(std::vector<Device> &devices) {
    if (!scanner) return Status::Error;
    if (!done.load(std::memory_order_acquire)) {
        if (millis() - started < durationMs + 3000) return Status::Running;
        stop();
        return Status::Error;
    }
    const auto results = scanner->getResults();
    for (int i = 0; i < results.getCount(); ++i) {
        const auto *device = results.getDevice(i);
        const std::string name = device->getName();
        devices.push_back({name.empty() ? String(device->getAddress().toString().c_str())
                                        : String(name.c_str()),
                           int(device->getRSSI())});
    }
    stop();
    std::sort(devices.begin(), devices.end(), [](const Device &a, const Device &b) { return a.dbm > b.dbm; });
    return Status::Ready;
}
}
