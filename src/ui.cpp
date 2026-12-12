// SPDX-License-Identifier: AGPL-3.0-only
#include "ui.h"
#include <algorithm>

namespace ui {
TFT_eSPI display;
namespace {
TFT_eSprite buffer(&display);
TFT_eSPI *draw = &display;
constexpr const char *appNames[] = {"Sub-GHz", "Infrared", "NFC", "Wi-Fi", "Bluetooth", "Files",
                                   "JavaScript", "Sound meter", "LED ring", "Stopwatch", "I2C scanner", "Diagnostics", "Settings", "About"};
static_assert(sizeof(appNames) / sizeof(appNames[0]) == appCount, "Each app needs a label");
}

TFT_eSPI &canvas() { return *draw; }

void begin() {
    display.init();
    display.setRotation(3);
    buffer.setColorDepth(16);
    if (buffer.createSprite(width, height)) draw = &buffer;
    display.fillScreen(background);
}

static void drawText(const char *value, int x, int y, int font, uint16_t color) {
    draw->setTextColor(color);
    draw->drawString(value, x, y, font);
}

static void pixelsAt(const char *value, int x, int y, int pixels, uint16_t color, int scale) {
    // Built-in font is ASCII. Display unsupported characters as '?'.
    if (pixels <= 0) return;
    char printable[width/6+1];
    const size_t limit = std::min(sizeof(printable)-1, size_t(pixels/(6*scale)));
    if (!limit) return;
    size_t i = 0;
    const auto *p = reinterpret_cast<const uint8_t *>(value);
    for (; *p && i < limit; ++p) {
        if ((*p & 0xC0) == 0x80) continue;
        printable[i++] = (*p >= 32 && *p <= 126) ? char(*p) : '?';
    }
    printable[i] = '\0';
    if (*p && i >= 3) memcpy(printable+i-3, "...", 3);
    draw->setTextSize(scale);
    drawText(printable, x, y, 1, color);
    draw->setTextSize(1);
}

void clipped(const char *value, int x, int y, int pixels, uint16_t color) {
    pixelsAt(value, x, y, std::min(width-x,pixels), color, bodyScale);
}

void label(const char *value, int x, int y, uint16_t color) {
    clipped(value, x, y, width-x, color);
}

void right(const char *value, int x, int y) {
    const int span = std::min(x, int(strlen(value))*cellWidth);
    clipped(value, x-span, y, span);
}

void frame(const char *hint, const board::Battery &battery, bool wifi, bool ble) {
    if (draw == &display) display.startWrite();
    draw->setTextSize(1);
    draw->setTextDatum(TL_DATUM);
    draw->setTextWrap(false);
    // TFT_eSPI 2.5.43 fillScreen() uses the sprite's inherited 170x320
    // panel size. Clear the full landscape canvas on both rendering paths.
    draw->fillRect(0, 0, width, height, background);
    draw->fillRect(0, 0, width, 25, text);
    draw->drawFastHLine(0, 148, width, text);
    for (int i=0; i<2; ++i) {
        int x=10+i*108;
        bool on=i ? ble : wifi;
        if (i) {
            draw->drawFastVLine(x+7,4,17,background);
            for (int sign : {-1,1}) {
                draw->drawLine(x+7,12+sign*8,x+13,12+sign*4,background);
                draw->drawLine(x+13,12+sign*4,x+1,12-sign*4,background);
            }
        } else {
            for (int n : {4,8}) {
                draw->drawLine(x+8-n,15-n/2,x+8,15-n,background);
                draw->drawLine(x+8,15-n,x+8+n,15-n/2,background);
            }
            draw->fillCircle(x+8,17,2,background);
        }
        drawText(i ? "BLE" : "Wi-Fi",x+22,4,2,background);
        const int badge=x+(i?53:63);
        if (on) draw->fillRoundRect(badge,5,30,15,3,background);
        else draw->drawRoundRect(badge,5,30,15,3,background);
        drawText(on?"ON":"OFF",badge+(on?9:6),9,1,on?text:background);
    }
    centeredPixels(hint, width/2, 152, bodyScale, 300);
    draw->drawRect(287, 7, 19, 11, background);
    draw->fillRect(306, 10, 2, 5, background);
    char value[8] = "--";
    if (battery.percent >= 0) {
        snprintf(value, sizeof(value), "%d%%", battery.percent);
        draw->fillRect(289, 9, battery.percent * 15 / 100, 7, background);
    }
    drawText(value, 280-draw->textWidth(value,2), 5, 2, background);
    if (battery.charging) drawText("+", 311, 5, 1, background);
}

void flush() {
    if (draw == &buffer) buffer.pushSprite(0, 0);
    else display.endWrite();
}

static void columnsAt(int x, int end, int y, const char *name, const char *detail, uint16_t color) {
    const int span = end-x;
    const int detailWidth = std::min(span-5*cellWidth, int(strlen(detail))*cellWidth);
    const int gap = detailWidth ? cellWidth : 0;
    clipped(name, x, y, span-detailWidth-gap, color);
    clipped(detail, end-detailWidth, y, detailWidth, color);
}

void pairLine(int y, const char *name, const char *detail) {
    columnsAt(12, 308, y, name, detail, text);
}

void centeredPixels(const char *value, int center, int y, int scale, int available) {
    const int natural = int(strlen(value))*6;
    while (scale > bodyScale && natural*scale > available) --scale;
    const int span = std::min(available, natural*scale);
    pixelsAt(value, center-span/2, y, span, text, scale);
}

void row(int y, const char *name, const char *detail, bool selected) {
    const uint16_t color = selected ? background : text;
    draw->fillRoundRect(10, y, 300, 22, 4, selected ? amber : panel);
    if (selected) label(">", 15, y+4, color);
    columnsAt(31, 303, y+4, name, detail, color);
}

void home(uint32_t now) {
    // The entire flame lives inside x=30..121. Sparks stay in the side gutters.
    constexpr const char *flame[] = {
        "             ##",
        "           ####",
        "          ####",
        "         #####",
        "        #######",
        "   #    ########",
        "   ##  ###### ###   #",
        "   ##  #####   ##  ##",
        "   ########    ######",
        "  #######       ######",
        "  #####          #####",
        " #####            ####",
        " ####              ###",
        "####               ####",
        "###                 ###",
        "###                 ###",
        "###                 ###",
        "###                 ###",
        " ###               ###",
        " ###               ###",
        "  ###             ###",
        "   ####         ####",
        "     #############",
        "       #########"
    };
    constexpr int lift[] = {0, 2, 4, 4, 2, 0, -2, -2};
    constexpr int lean[] = {0, 1, 0, -1, -1, 0, 1, 0};
    const int phase = (now/200)%8;
    const int top = 36-lift[phase];
    auto block = [top](int x,int y,int w,int h,uint16_t color) {
        draw->fillRect(30+x*4,top+y*4,w*4,h*4,color);
    };
    for (int y=0;y<24;++y) {
        const char *s = flame[y];
        const int offset = y < 5 ? lean[phase] : 0;
        for (int x=0;s[x];) {
            if (s[x]!='#') { ++x; continue; }
            int start=x;
            while (s[x]=='#') ++x;
            block(start+offset,y,x-start,1,text);
        }
    }
    for (int x : {6,14}) {
        if (now%4200 >= 4000) block(x,15,3,1,text);
        else {
            block(x,13,3,3,text);
            block(x,13,1,1,background);
        }
    }
    block(9,17,1,1,text);
    block(13,17,1,1,text);
    block(10,18,3,1,text);
    block(4,17,2,1,text);
    block(17,17,2,1,text);
    int radius = 23-lift[phase];
    draw->fillRect(76-radius,139,2*radius,3,text);
    draw->fillRect(82-radius,142,2*radius-12,1,text);
    for (int i=0;i<4;i++) {
        const int x = i%2 ? 132 : 16;
        const int y = 124-((now/200*3+i*23)%80);
        draw->fillRect(x,y,4,5,text);
        if (i%2 == phase%2) draw->fillRect(x-2,y+2,8,2,text);
    }
    centeredPixels("EMBER",229,47,5,158);
    draw->fillRect(158,98,36,2,text);
    centeredPixels("UPTIME",229,95,1,62);
    draw->fillRect(264,98,36,2,text);
    char uptime[16];
    snprintf(uptime,sizeof uptime,"%02lu:%02lu:%02lu",now/3600000UL,now/60000UL%60,now/1000UL%60);
    centeredPixels(uptime,229,113,2,154);
}

void menu(int selected) {
    constexpr int visible = 4;
    int first = constrain(selected - 1, 0, appCount - visible);
    draw->drawFastVLine(313,29,115,text);
    draw->fillRect(311,29+first*91/(appCount-visible),5,24,text);
    for (int i = first; i < first+visible; ++i) {
        const int y = 28 + (i-first)*30;
        const bool active = i == selected;
        const uint16_t color = active ? background : amber;
        if (active) draw->fillRoundRect(5,y,300,27,5,text);
        const int cx = 24;
        const int cy = y + 13;
        switch (static_cast<App>(i)) {
            case App::Infrared:
                draw->drawRect(19,cy-8,11,17,color);
                for(int n=0;n<6;n++) draw->fillRect(21+n%2*4,cy-5+n/2*4,2,2,color);
                break;
            case App::Nfc:
                draw->drawRect(15,cy-6,19,13,color);
                draw->fillRect(18,cy-2,5,5,color);
                draw->drawFastHLine(25,cy,6,color);
                break;
            case App::Mic:
                for(int n=-2;n<=2;n++) {
                    int h = 8-abs(n)*3;
                    draw->fillRect(cx+n*4,cy-h,2,h*2,color);
                }
                break;
            case App::Ring:
                draw->drawCircle(cx,cy,8,color);
                draw->drawCircle(cx,cy,4,color);
                break;
            case App::Clock:
                draw->drawCircle(cx,cy,8,color);
                draw->drawFastVLine(cx,cy-5,6,color);
                draw->drawFastHLine(cx,cy,5,color);
                break;
            case App::Bus:
                for(int n=-7;n<=7;n+=7) {
                    draw->drawFastVLine(cx+n,cy-7,14,color);
                    draw->fillRect(cx+n-2,cy-2,5,5,color);
                }
                break;
            case App::Radio:
                draw->drawTriangle(cx - 7, cy - 6, cx + 7, cy - 6, cx, cy + 2, color);
                draw->drawFastVLine(cx, cy + 2, 6, color);
                break;
            case App::Wifi:
                draw->drawLine(cx - 9, cy - 3, cx, cy - 8, color);
                draw->drawLine(cx, cy - 8, cx + 9, cy - 3, color);
                draw->drawLine(cx - 5, cy + 1, cx, cy - 2, color);
                draw->drawLine(cx, cy - 2, cx + 5, cy + 1, color);
                draw->fillCircle(cx, cy + 5, 2, color);
                break;
            case App::Bluetooth:
                draw->drawFastVLine(cx, cy - 8, 17, color);
                draw->drawLine(cx, cy - 8, cx + 5, cy - 4, color);
                draw->drawLine(cx + 5, cy - 4, cx - 5, cy + 5, color);
                draw->drawLine(cx, cy + 8, cx + 5, cy + 4, color);
                draw->drawLine(cx + 5, cy + 4, cx - 5, cy - 5, color);
                break;
            case App::Files:
                draw->drawRoundRect(cx - 8, cy - 4, 17, 12, 2, color);
                draw->drawFastHLine(cx - 7, cy - 7, 7, color);
                break;
            case App::Scripts:
                draw->drawLine(cx - 9, cy, cx - 4, cy - 5, color);
                draw->drawLine(cx - 9, cy, cx - 4, cy + 5, color);
                draw->drawLine(cx + 9, cy, cx + 4, cy - 5, color);
                draw->drawLine(cx + 9, cy, cx + 4, cy + 5, color);
                draw->drawLine(cx - 2, cy + 7, cx + 2, cy - 7, color);
                break;
            case App::Diagnostics:
                draw->drawRect(cx - 6, cy - 6, 13, 13, color);
                draw->drawFastHLine(cx - 10, cy, 21, color);
                draw->drawFastVLine(cx, cy - 10, 21, color);
                break;
            case App::Settings:
                for (int n = -6; n <= 6; n += 6) {
                    draw->drawFastHLine(cx - 9, cy + n, 19, color);
                    draw->fillRect(cx + n - 1, cy + n - 2, 3, 5, color);
                }
                break;
            case App::About:
                draw->drawCircle(cx, cy, 8, color);
                draw->fillRect(cx, cy - 1, 2, 6, color);
                draw->drawPixel(cx, cy - 4, color);
                break;
            case App::Count: break;
        }
        clipped(appNames[i],47,y+6,222,color);
        if(active) label(">",281,y+6,color);
    }
}
}
