// SPDX-License-Identifier: AGPL-3.0-only
// Adapted for Amber on 2026-12-10 from Bruce 1.17's T-Embed board and encoder HAL.
#include "board.h"

#include <RotaryEncoder.h>
#include <Wire.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>

namespace {
constexpr uint8_t encoderA = 4;
constexpr uint8_t encoderB = 5;
constexpr uint8_t selectPin = 0;
constexpr gpio_num_t backPin = GPIO_NUM_6;
constexpr gpio_num_t power = GPIO_NUM_15;
constexpr uint8_t gauge = 0x55;
constexpr uint8_t charger = 0x6B;
constexpr uint8_t pwmChannel = 0;
constexpr uint32_t sleepHoldMs = 1500;

RotaryEncoder *encoder = nullptr;
long previousPosition = 0;
bool i2cReady = false;

void IRAM_ATTR encoderTick() {
    encoder->tick();
}

class Button {
public:
    explicit Button(uint8_t pin) : pin(pin) {}

    void begin() {
        pinMode(pin, INPUT_PULLUP);
        stable = raw = digitalRead(pin) == LOW;
        changedAt = millis();
    }

    bool update(uint32_t now) {
        const bool reading = digitalRead(pin) == LOW;
        if (reading != raw) {
            raw = reading;
            changedAt = now;
        }
        if (raw == stable || now - changedAt < 25) return false;
        stable = raw;
        return true;
    }

    bool down() const { return stable; }
    bool rawDown() const { return raw; }
    uint32_t transitionAt() const { return changedAt; }

private:
    uint8_t pin;
    bool stable = false;
    bool raw = false;
    uint32_t changedAt = 0;
};

Button selectButton(selectPin);
Button backButton(backPin);
bool backStarted = false;
uint32_t backDownAt = 0;

board::BackAction readBack(uint32_t now) {
    using board::BackAction;
    if (backButton.update(now)) {
        if (backButton.down()) {
            backStarted = true;
            backDownAt = backButton.transitionAt();
        } else if (backStarted) {
            backStarted = false;
            return backButton.transitionAt() - backDownAt >= sleepHoldMs ? BackAction::Sleep : BackAction::Tap;
        }
    }
    // A held button at boot (including the wake press) doesn't start a gesture.
    const uint32_t heldUntil = backButton.rawDown() ? now : backButton.transitionAt();
    return backStarted && heldUntil - backDownAt >= sleepHoldMs ? BackAction::Armed : BackAction::None;
}

int readRegister(uint8_t address, uint8_t reg, uint8_t length) {
    if (!i2cReady) return -1;
    Wire.beginTransmission(address);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return -1;
    if (Wire.requestFrom(address, length) != length) return -1;
    int value = Wire.read();
    if (length == 2) value |= Wire.read() << 8;
    return value;
}
}

namespace board {
void begin() {
    // Release the wake pad and any RTC holds left by an older installation.
    for (gpio_num_t pin : {backPin, power, static_cast<gpio_num_t>(backlight)}) {
        rtc_gpio_hold_dis(pin);
        rtc_gpio_deinit(pin);
    }
    pinMode(backlight, OUTPUT);
    digitalWrite(backlight, LOW);
    for (uint8_t pin : {radioSelect, sdSelect, uint8_t(TFT_CS)}) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
    }
    pinMode(power, OUTPUT);
    digitalWrite(power, HIGH);
    delay(120);  // Let the rail settle before SPI reset and I2C probing.
    pinMode(irRx, INPUT_PULLUP);
    selectButton.begin();
    backButton.begin();
    static RotaryEncoder dial(encoderA, encoderB, RotaryEncoder::LatchMode::TWO03);
    encoder = &dial;
    previousPosition = encoder->getPosition();
    attachInterrupt(digitalPinToInterrupt(encoderA), encoderTick, CHANGE);
    attachInterrupt(digitalPinToInterrupt(encoderB), encoderTick, CHANGE);
    i2cReady = Wire.begin(8, 18, 100000);
    Wire.setTimeOut(30);
}

Input readInput() {
    const uint32_t now = millis();
    const long position = encoder->getPosition();
    const int steps = previousPosition - position;
    previousPosition = position;
    const BackAction back = readBack(now);
    const bool select = selectButton.update(now) && selectButton.down();
    const bool backDown = backButton.down() || backButton.rawDown();
    return {backDown ? 0 : steps, !backDown && select, back};
}

Battery readBattery() {
    const int soc = readRegister(gauge, 0x2C, 2);
    const int mv = readRegister(gauge, 0x08, 2);
    const int status = readRegister(charger, 0x0B, 1);
    const int chargeState = (status >> 3) & 3;
    return {soc >= 0 && soc <= 100 ? soc : -1,
            mv >= 2500 && mv <= 5000 ? mv : -1,
            status >= 0 && (chargeState == 1 || chargeState == 2)};
}

bool probeI2c(uint8_t address) {
    if (!i2cReady) return false;
    Wire.beginTransmission(address);
    return Wire.endTransmission() == 0;
}

void beginBacklight() {
    ledcSetup(pwmChannel, 5000, 8);
    ledcAttachPin(backlight, pwmChannel);
}

void setBrightness(uint8_t percent) {
    ledcWrite(pwmChannel, percent * 255 / 100);
}

bool prepareWake() {
    // T-Embed CC1101 factory firmware uses EXT1 on the active-low user key.
    // Keep RTC pull-up power available while the peripheral rail is off.
    if (rtc_gpio_init(backPin) == ESP_OK &&
        rtc_gpio_set_direction(backPin, RTC_GPIO_MODE_INPUT_ONLY) == ESP_OK &&
        rtc_gpio_pulldown_dis(backPin) == ESP_OK &&
        rtc_gpio_pullup_en(backPin) == ESP_OK &&
        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON) == ESP_OK &&
        esp_sleep_enable_ext1_wakeup(1ULL << backPin, ESP_EXT1_WAKEUP_ANY_LOW) == ESP_OK) {
        delay(30);
        if (rtc_gpio_get_level(backPin)) return true;
    }
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_AUTO);
    rtc_gpio_deinit(backPin);
    backButton.begin();
    return false;
}

[[noreturn]] void enterDeepSleep() {
    ledcDetachPin(backlight);
    pinMode(backlight, OUTPUT);
    digitalWrite(backlight, LOW);
    digitalWrite(power, LOW);
    esp_deep_sleep_start();
}
}
