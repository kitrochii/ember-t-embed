#pragma once

#include <Arduino.h>

namespace board {
constexpr uint8_t sck = 11;
constexpr uint8_t miso = 10;
constexpr uint8_t sdSelect = 13;
constexpr uint8_t radioSelect = 12;
constexpr uint8_t radioSw1 = 47;
constexpr uint8_t radioSw0 = 48;
constexpr uint8_t irRx = 1;
constexpr uint8_t backlight = 21;
constexpr uint8_t pn532Address = 0x24;

enum class BackAction { None, Tap, Armed, Sleep };

struct Input {
    int steps;
    bool select;
    BackAction back;
};

struct Battery {
    int percent;
    int millivolts;
    bool charging;
};

void begin();
Input readInput();
Battery readBattery();
bool probeI2c(uint8_t address);
void beginBacklight();
void setBrightness(uint8_t percent);
bool prepareWake();
[[noreturn]] void enterDeepSleep();
}
