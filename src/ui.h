#pragma once

#include "board.h"
#include <TFT_eSPI.h>

namespace ui {
constexpr int width = 320;
constexpr int height = 170;
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
constexpr uint16_t background = rgb(255, 154, 30);
constexpr uint16_t panel = background;
constexpr uint16_t text = rgb(19, 13, 5);
constexpr uint16_t amber = text;
constexpr uint16_t muted = text;

enum class App : uint8_t { Radio, Infrared, Nfc, Wifi, Bluetooth, Files, Scripts, Mic, Ring, Clock, Bus, Diagnostics, Settings, About, Count };
constexpr int appCount = static_cast<int>(App::Count);

extern TFT_eSPI display;
TFT_eSPI &canvas();
void begin();
void frame(const char *hint, const board::Battery &battery, bool wifi, bool ble);
void flush();
constexpr int bodyScale = 2;
constexpr int cellWidth = 6 * bodyScale;
constexpr int columns = (width - 24) / cellWidth;
void label(const char *value, int x, int y, uint16_t color = text);
void right(const char *value, int x, int y);
void clipped(const char *value, int x, int y, int pixels, uint16_t color = text);
void row(int y, const char *name, const char *detail, bool selected);
void pairLine(int y, const char *name, const char *detail);
void centeredPixels(const char *value, int center, int y, int scale, int available);
void home(uint32_t now);
void menu(int selected);
}
