#pragma once

#include <Arduino.h>
#include <SPI.h>

class Radio {
public:
    explicit Radio(SPIClass &spi) : spi(spi) {}
    bool tune(uint32_t hz);
    void sleep();
    bool readRssi(int &dbm);

private:
    bool exchange(uint8_t header, uint8_t *value, bool write = false);
    bool waitReady();
    bool strobe(uint8_t command);
    bool reset();

    SPIClass &spi;
    bool awake = false;
};
