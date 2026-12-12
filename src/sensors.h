#pragma once
#include <Arduino.h>

namespace sensors {
void startIR();
void stopIR();
bool readIR(uint32_t &code);
String scanTag();
bool beginMic();
int micLevel();
void endMic();
bool setRing(uint8_t red, uint8_t green, uint8_t blue);
}
