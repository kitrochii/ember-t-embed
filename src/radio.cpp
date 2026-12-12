// SPDX-License-Identifier: AGPL-3.0-only
#include "radio.h"
#include "board.h"

namespace {
constexpr uint8_t sres = 0x30;
constexpr uint8_t srx = 0x34;
constexpr uint8_t sidle = 0x36;
constexpr uint8_t spwd = 0x39;
constexpr uint8_t versionReg = 0x31;
constexpr uint8_t rssiReg = 0x34;
constexpr uint8_t marcstateReg = 0x35;
constexpr uint8_t readStatus = 0xC0;
}

bool Radio::waitReady() {
    const uint32_t started = micros();
    while (digitalRead(board::miso) == HIGH) {
        if (micros() - started >= 2000) return false;
    }
    return true;
}

bool Radio::exchange(uint8_t header, uint8_t *value, bool write) {
    spi.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(board::radioSelect, LOW);
    const bool ready = waitReady();
    if (ready) {
        spi.transfer(header);
        if (value) {
            const uint8_t response = spi.transfer(write ? *value : 0);
            if (!write) *value = response;
        }
    }
    digitalWrite(board::radioSelect, HIGH);
    spi.endTransaction();
    return ready;
}

bool Radio::strobe(uint8_t command) {
    return exchange(command, nullptr);
}

bool Radio::reset() {
    // TI's manual reset sequence; leave any other SPI clients deselected.
    spi.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(board::radioSelect, LOW);
    delayMicroseconds(10);
    digitalWrite(board::radioSelect, HIGH);
    delayMicroseconds(45);
    digitalWrite(board::radioSelect, LOW);
    bool ready = waitReady();
    if (ready) {
        spi.transfer(sres);
        ready = waitReady();
    }
    digitalWrite(board::radioSelect, HIGH);
    spi.endTransaction();
    return ready;
}

bool Radio::tune(uint32_t hz) {
    sleep();
    if (!reset()) return false;
    uint8_t version;
    if (!exchange(readStatus | versionReg, &version) || version == 0 || version == 0xFF) return false;
    awake = true;

    // Antenna path and GPIO wiring follow Bruce 1.17's T-Embed CC1101 board.
    pinMode(board::radioSw1, OUTPUT);
    pinMode(board::radioSw0, OUTPUT);
    digitalWrite(board::radioSw1, hz < 500000000);
    digitalWrite(board::radioSw0, hz > 350000000);
    delay(10);

    const uint32_t word = (uint64_t(hz) * 65536 + 13000000) / 26000000;
    // Continuous asynchronous RX: no sync gate, packet FIFO or GDO output.
    struct Register { uint8_t address; uint8_t value; };
    const Register profile[] = {
        {0x00, 0x2E}, {0x02, 0x2E}, {0x08, 0x32},
        {0x0D, uint8_t(word >> 16)}, {0x0E, uint8_t(word >> 8)}, {0x0F, uint8_t(word)},
        {0x10, 0x87}, {0x11, 0x83}, {0x12, 0x30}, {0x18, 0x18},
    };
    for (auto reg : profile) {
        if (!exchange(reg.address, &reg.value, true)) {
            sleep();
            return false;
        }
    }
    if (strobe(srx)) {
        const uint32_t started = millis();
        do {
            uint8_t state;
            if (!exchange(readStatus | marcstateReg, &state)) break;
            if ((state & 0x1F) == 0x0D) return true;
            delay(1);
        } while (millis() - started < 30);
    }
    sleep();
    return false;
}

void Radio::sleep() {
    if (!awake) return;
    strobe(sidle);
    strobe(spwd);
    awake = false;
}

bool Radio::readRssi(int &dbm) {
    uint8_t value;
    if (!awake || !exchange(readStatus | rssiReg, &value)) return false;
    dbm = static_cast<int8_t>(value) / 2 - 74;
    return true;
}
