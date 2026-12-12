// SPDX-License-Identifier: AGPL-3.0-only
#include "ble_survey.h"
#include "board.h"
#include "js_vm.h"
#include "radio.h"
#include "ui.h"
#include "sensors.h"
#include <qrcode.h>

#include <Preferences.h>
#include <SD.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <algorithm>
#include <memory>
#include <vector>

namespace {
enum class Page { Home, Menu, Radio, Wifi, Bluetooth, Files, FileInfo, Viewer, Script, Diagnostics, Settings, About,
                  Infrared, Nfc, Clock, Bus, Mic, Ring };
bool micActive = false;
int level = -96, maxLevel = -96;
struct Color {const char *name; uint8_t r,g,b;};
constexpr Color colors[] = {{"Off",0,0,0},{"Amber",32,9,0},{"White",24,24,24},
                            {"Red",32,0,0},{"Green",0,32,0},{"Blue",0,0,32},{"Purple",20,0,26}};
int ring = 0;
bool ringOk = true;
void applyRing() {
    auto c = colors[ring];
    ringOk = sensors::setRing(c.r,c.g,c.b);
}
uint32_t irCode = 0, irCount = 0;
String tagStatus;
uint32_t elapsed = 0, started = 0;
bool running = false;
uint8_t addresses[112];
int addressCount = 0, addressIndex = 0;

void scanBus() {
    addressCount = addressIndex = 0;
    for (int i=8;i<120;i++) if (board::probeI2c(i)) addresses[addressCount++] = i;
}
Page page = Page::Home;
int menuItem = 0;
bool dirty = true;
bool sleepArmed = false;
bool sleepRequested = false;
board::Battery battery{-1, -1, false};

void frame(const char *hint) {
    ui::frame(hint, battery, WiFi.getMode()!=WIFI_OFF, ble::active());
}

Preferences prefs;
bool prefsReady = false;
constexpr uint8_t brightnessLevels[] = {15, 30, 50, 75, 100};
constexpr int brightnessCount = sizeof(brightnessLevels) / sizeof(brightnessLevels[0]);
int brightness = 3;
int savedBrightness = 3;
bool reverseDial = false;
bool editing = false;
int setting = 0;

struct Channel { uint32_t hz; const char *name; };
constexpr Channel channels[] = {{315000000, "315.00"}, {433920000, "433.92"},
                                {868350000, "868.35"}, {915000000, "915.00"}};
constexpr int channelCount = sizeof(channels) / sizeof(channels[0]);
Radio radio(TFT_eSPI::getSPIinstance());
int channel = 1;
constexpr int sampleCount = 96;
int8_t samples[sampleCount];
int sampleHead = 0;
int samplesTaken = 0;
int rssi = 0;
int peak = -128;
bool radioReady = false;
uint32_t radioAt = 0;

struct Network { String name; int dbm; int channel; };
std::vector<Network> networks;
constexpr size_t networkLimit = 32;
bool networksTruncated = false;
enum class Scan { Running, Ready, Error };
Scan scan = Scan::Error;
uint32_t scanAt = 0;
int wifiItem = 0;
std::vector<ble::Device> devices;
ble::Status bleStatus = ble::Status::Error;
int bleItem = 0;

struct Entry { String name; bool directory; size_t bytes; };
std::vector<Entry> entries;
constexpr size_t entryLimit = 128;
String directory = "/";
String fileNotice;
bool mounted = false;
bool directoryOk = false;
bool listTruncated = false;
bool scriptsOnly = false;
int fileItem = 0;

constexpr size_t scriptLimit = 16 * 1024;
constexpr int consoleRows = 32;
constexpr size_t consoleWidth = 48;
struct ScriptConsole {
    char lines[consoleRows][consoleWidth + 1]{};
    int current = 0;
    int top = 0;
    int count = 1;
    size_t column = 0;
    uint32_t started = 0;
    uint32_t updated = 0;
    const char *status = "";
    bool running = false;
    bool canceled = false;
} console;

volatile uint32_t irEdges = 0;
uint32_t lastIrEdges = 0;
uint32_t irRate = 0;
bool nfcFound = false;

int wrap(int index, int delta, int count) {
    return (index + (delta % count) + count) % count;
}

bool isScript(const String &name) {
    return name.length() > 3 && name.substring(name.length() - 3).equalsIgnoreCase(".js");
}

String childPath(const String &name) {
    String path = directory;
    if (path != "/") path += '/';
    path += name;
    return path;
}

void tuneRadio() {
    sampleHead = samplesTaken = 0;
    peak = -128;
    radioReady = radio.tune(channels[channel].hz);
    radioAt = millis();
}

void stopWifi() {
    if (scan == Scan::Running) esp_wifi_scan_stop();
    WiFi.mode(WIFI_OFF);
    WiFi.scanDelete();
}

void startWifi() {
    stopWifi();
    wifiItem = 0;
    networks.clear();
    networksTruncated = false;
    scan = Scan::Error;
    if (WiFi.mode(WIFI_STA)) {
        const int result = WiFi.scanNetworks(true, false, true, 180);
        if (result == WIFI_SCAN_RUNNING) {
            scan = Scan::Running;
            scanAt = millis();
            return;
        }
    }
    stopWifi();
}

void updateWifi(uint32_t now) {
    if (scan != Scan::Running) return;
    const int count = WiFi.scanComplete();
    if (count == WIFI_SCAN_RUNNING && now - scanAt < 12000) return;
    if (count >= 0) {
        const auto stronger = [](const Network &a, const Network &b) { return a.dbm > b.dbm; };
        networksTruncated = size_t(count) > networkLimit;
        for (int i = 0; i < count; ++i) {
            const int dbm = WiFi.RSSI(i);
            if (networks.size() < networkLimit) {
                networks.push_back({WiFi.SSID(i), dbm, WiFi.channel(i)});
            } else {
                auto weakest = std::max_element(networks.begin(), networks.end(), stronger);
                if (dbm > weakest->dbm) *weakest = {WiFi.SSID(i), dbm, WiFi.channel(i)};
            }
        }
        std::sort(networks.begin(), networks.end(), stronger);
        scan = Scan::Ready;
    }
    stopWifi();
    if (count < 0) scan = Scan::Error;
    dirty = true;
}

void startBle() {
    devices.clear();
    bleItem = 0;
    bleStatus = ble::start() ? ble::Status::Running : ble::Status::Error;
}

bool listDirectory(const String &path) {
    File dir = SD.open(path.c_str());
    if (!dir || !dir.isDirectory()) return false;
    entries.clear();
    fileNotice = "";
    listTruncated = false;
    for (File file = dir.openNextFile(); file; file = dir.openNextFile()) {
        const String name = file.name();
        const bool folder = file.isDirectory();
        if (scriptsOnly && !folder && !isScript(name)) continue;
        if (entries.size() == entryLimit) {
            listTruncated = true;
            break;
        }
        entries.push_back({name, folder, file.size()});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.directory != b.directory) return a.directory;
        return a.name.compareTo(b.name) < 0;
    });
    directory = path;
    fileItem = 0;
    return true;
}

void openCard() {
    if (mounted) SD.end();
    mounted = SD.begin(board::sdSelect, TFT_eSPI::getSPIinstance(), 4000000);
    directoryOk = mounted && ((scriptsOnly && listDirectory("/interpreter")) || listDirectory("/"));
    if (!directoryOk) entries.clear();
}

void IRAM_ATTR countIr() {
    ++irEdges;
}

void probeNfc() {
    nfcFound = board::probeI2c(board::pn532Address);
}

void render(uint32_t now);

void updateSleepRequest(board::BackAction action) {
    const bool armed = action == board::BackAction::Armed;
    dirty |= sleepArmed != armed;
    sleepArmed = armed;
    sleepRequested |= action == board::BackAction::Sleep;
}

void appendConsole(void *, const void *bytes, size_t size) {
    const auto *text = static_cast<const char *>(bytes);
    for (size_t i = 0; i < size; ++i) {
        const char ch = text[i];
        if (ch == '\r') continue;
        if (ch == '\n' || console.column == consoleWidth) {
            console.current = (console.current + 1) % consoleRows;
            console.count = std::min(console.count + 1, consoleRows);
            console.column = 0;
            console.lines[console.current][0] = '\0';
            if (ch == '\n') continue;
        }
        console.lines[console.current][console.column++] = ch == '\0' ? '?' : ch;
        console.lines[console.current][console.column] = '\0';
    }
}

constexpr int visibleConsoleLines = 6;

int consoleLineCount() {
    return console.count - (console.column == 0 ? 1 : 0);
}

int lastConsolePage() {
    return std::max(0, consoleLineCount() - visibleConsoleLines);
}

int pollScript(void *) {
    const uint32_t now = millis();
    const auto back = board::readInput().back;
    updateSleepRequest(back);
    if (back == board::BackAction::Tap) console.canceled = true;
    if (sleepRequested || console.canceled || now - console.started >= 8000) return 1;
    if (now - console.updated >= 100) {
        console.updated = now;
        console.top = lastConsolePage();
        render(now);
        delay(1);
    }
    return 0;
}

void runScript() {
    console = ScriptConsole{};
    page = Page::Script;
    const auto &entry = entries[fileItem];
    File file = SD.open(childPath(entry.name).c_str(), FILE_READ);
    if (!file || file.isDirectory()) {
        console.status = "Cannot open file";
        return;
    }
    const size_t size = file.size();
    if (size > scriptLimit) {
        console.status = "File exceeds 16 KiB";
        return;
    }
    std::unique_ptr<char[]> source(new (std::nothrow) char[size + 1]);
    if (!source) {
        console.status = "Not enough memory";
        return;
    }
    if (file.read(reinterpret_cast<uint8_t *>(source.get()), size) != size) {
        console.status = "Cannot read file";
        return;
    }
    file.close();
    source[size] = '\0';
    console.started = console.updated = millis();
    console.running = true;
    console.status = "Running";
    render(console.started);
    const JsHost host{appendConsole, pollScript, []() -> uint32_t { return millis(); },
                      [](uint32_t ms) { delay(ms); }, nullptr};
    switch (js_vm_run(source.get(), size, entry.name.c_str(), &host)) {
        case JS_RUN_OK: console.status = "Finished"; break;
        case JS_RUN_ERROR: console.status = "JavaScript error"; break;
        case JS_RUN_STOPPED: console.status = console.canceled ? "Stopped" : "Time limit"; break;
        case JS_RUN_NO_MEMORY: console.status = "Not enough memory"; break;
    }
    console.running = false;
    console.top = lastConsolePage();
}

enum class Mode { Text, Hex, QR };
Mode mode;
int block;
constexpr int blockSize = 8*8;
uint8_t content[blockSize+1];
int bytesRead;
void readBlock() {
    bytesRead = -1;
    File f = SD.open(childPath(entries[fileItem].name));
    if (!f || !f.seek(uint32_t(block)*blockSize)) return;
    int n = f.read(content, blockSize);
    if (n<0 || n>blockSize || (!n && entries[fileItem].bytes)) return;
    bytesRead = n;
    content[n] = 0;
}

void drawQR(esp_qrcode_handle_t qr) {
    int size = esp_qrcode_get_size(qr);
    int scale = 120/(size+8);
    auto &v = ui::canvas();
    v.fillRect(100,26,120,120,TFT_WHITE);
    for(int y=0;y<size;y++) for(int x=0;x<size;x++)
        if(esp_qrcode_get_module(qr,x,y))
            v.fillRect(160-size*scale/2+x*scale,86-size*scale/2+y*scale,scale,scale,TFT_BLACK);
}

void drawViewer() {
    char line[52];
    snprintf(line,sizeof line,"%s %d/%u   OK: mode   Back: file",mode==Mode::Hex?"HEX":mode==Mode::QR?"QR":"TEXT",
             block+1, unsigned(std::max(size_t(1),entries[fileItem].bytes)-1)/blockSize+1);
    frame(mode==Mode::QR ? "OK: text    Back: file" : line);
    if (bytesRead<=0) {
        ui::label(bytesRead?"Card read error":"Empty file",12,65);
    } else if (mode==Mode::QR) {
        esp_qrcode_config_t cfg = {drawQR,5,ESP_QRCODE_ECC_LOW};
        if (esp_qrcode_generate(&cfg,reinterpret_cast<char*>(content))!=ESP_OK)
            ui::label("QR unavailable",12,65);
    } else if (mode==Mode::Hex) {
        for(int i=0;i<bytesRead;i+=8) {
            int pos = snprintf(line,sizeof line,"%08X   ",block*blockSize+i);
            for(int j=i;j<i+8 && j<bytesRead;j++) pos+=snprintf(line+pos,sizeof line-pos,"%02X ",content[j]);
            ui::label(line,14,34+i/8*14,1);
        }
    } else {
        auto &v=ui::canvas();
        v.setTextSize(2);
        for(int i=0;i<bytesRead;i+=24) {
            int n=std::min(bytesRead-i,24);
            for(int j=0;j<n;j++) {
                uint8_t c=content[i+j];
                line[j]=c>=32 && c<127?c:'.';
            }
            line[n]=0;
            ui::label(line,12,49+i/24*26,1);
        }
        v.setTextSize(1);
    }
}

void openApp() {
    switch (static_cast<ui::App>(menuItem)) {
        case ui::App::Ring: page = Page::Ring; applyRing(); break;
        case ui::App::Mic:
            page = Page::Mic;
            level = maxLevel = -96;
            micActive = sensors::beginMic();
            break;
        case ui::App::Clock: page = Page::Clock; break;
        case ui::App::Bus: page = Page::Bus; scanBus(); break;
        case ui::App::Infrared:
            page = Page::Infrared;
            irCount = 0;
            sensors::startIR();
            break;
        case ui::App::Nfc: page = Page::Nfc; tagStatus = "Press OK to check"; break;
        case ui::App::Radio:
            page = Page::Radio;
            tuneRadio();
            break;
        case ui::App::Wifi:
            page = Page::Wifi;
            startWifi();
            break;
        case ui::App::Bluetooth:
            page = Page::Bluetooth;
            startBle();
            break;
        case ui::App::Files:
        case ui::App::Scripts:
            scriptsOnly = static_cast<ui::App>(menuItem) == ui::App::Scripts;
            page = Page::Files;
            openCard();
            break;
        case ui::App::Diagnostics:
            page = Page::Diagnostics;
            probeNfc();
            irEdges = lastIrEdges = irRate = 0;
            attachInterrupt(digitalPinToInterrupt(board::irRx), countIr, FALLING);
            break;
        case ui::App::Settings:
            page = Page::Settings;
            setting = 0;
            break;
        case ui::App::About:
            page = Page::About;
            break;
        case ui::App::Count: break;
    }
}

void goBack() {
    switch (page) {
        case Page::Home: return;
        case Page::Menu: page = Page::Home; return;
        case Page::Infrared: sensors::stopIR(); break;
        case Page::Nfc: case Page::Bus: case Page::Clock: case Page::Ring: break;
        case Page::Mic:
            if(micActive) sensors::endMic();
            micActive = false;
            break;
        case Page::Viewer: page = Page::FileInfo; return;
        case Page::Radio: radio.sleep(); break;
        case Page::Wifi:
            stopWifi();
            scan = Scan::Error;
            networks.clear();
            break;
        case Page::Bluetooth:
            ble::stop();
            devices.clear();
            break;
        case Page::Files:
            if (directoryOk && directory != "/") {
                const int slash = directory.lastIndexOf('/');
                const String previous = directory.substring(slash + 1);
                if (listDirectory(slash == 0 ? String("/") : directory.substring(0, slash))) {
                    for (int i = 0; i < int(entries.size()); ++i) {
                        if (entries[i].directory && entries[i].name == previous) {
                            fileItem = i;
                            break;
                        }
                    }
                } else {
                    fileNotice = "Cannot open parent folder";
                }
                return;
            }
            if (mounted) SD.end();
            mounted = directoryOk = false;
            entries.clear();
            break;
        case Page::FileInfo: page = Page::Files; return;
        case Page::Script: page = Page::FileInfo; return;
        case Page::Diagnostics: detachInterrupt(digitalPinToInterrupt(board::irRx)); break;
        case Page::Settings:
            if (editing) {
                editing = false;
                brightness = savedBrightness;
                board::setBrightness(brightnessLevels[brightness]);
                return;
            }
            break;
        case Page::About: break;
    }
    page = Page::Menu;
}

void select() {
    switch (page) {
        case Page::Home: page = Page::Menu; break;
        case Page::Menu: openApp(); break;
        case Page::Mic: maxLevel=-96; break;
        case Page::Ring: ring=0; applyRing(); break;
        case Page::Clock:
            if (running) elapsed += millis()-started;
            else started = millis();
            running = !running;
            break;
        case Page::Bus: scanBus(); break;
        case Page::Infrared: irCount=0; break;
        case Page::Nfc:
            frame("Reading...");
            ui::label("Hold tag near the antenna",12,70);
            ui::flush();
            tagStatus=sensors::scanTag();
            break;
        case Page::Radio: tuneRadio(); break;
        case Page::Wifi: if (scan != Scan::Running) startWifi(); break;
        case Page::Bluetooth: if (bleStatus != ble::Status::Running) startBle(); break;
        case Page::Files:
            if (!directoryOk || entries.empty()) {
                if (!mounted || !directoryOk) openCard();
                else directoryOk = listDirectory(directory);
            } else if (entries[fileItem].directory) {
                if (!listDirectory(childPath(entries[fileItem].name))) fileNotice = "Cannot open folder";
            } else {
                page = Page::FileInfo;
            }
            break;
        case Page::FileInfo:
            if (isScript(entries[fileItem].name)) runScript();
            else {
                page = Page::Viewer;
                mode = Mode::Text;
                block = 0;
                readBlock();
            }
            break;
        case Page::Viewer:
            if(mode==Mode::Text) mode=Mode::Hex;
            else if(mode==Mode::Hex && bytesRead>0 && size_t(bytesRead)==entries[fileItem].bytes &&
                    !memchr(content,0,bytesRead)) mode=Mode::QR;
            else mode=Mode::Text;
            break;
        case Page::Script: runScript(); break;
        case Page::Diagnostics: probeNfc(); break;
        case Page::Settings:
            if (setting == 0) {
                if (editing) {
                    if (prefsReady && brightness != savedBrightness) prefs.putUChar("bright", brightness);
                    savedBrightness = brightness;
                }
                editing = !editing;
            } else {
                reverseDial = !reverseDial;
                if (prefsReady) prefs.putBool("reverse", reverseDial);
            }
            break;
        case Page::About: break;
    }
}

void move(int delta) {
    switch (page) {
        case Page::Home:
            page = Page::Menu;
            break;
        case Page::Menu: menuItem = wrap(menuItem, delta, ui::appCount); break;
        case Page::Bus: if(addressCount) addressIndex=wrap(addressIndex,delta,addressCount); break;
        case Page::Clock: if(!running) elapsed=0; break;
        case Page::Ring:
            ring = wrap(ring,delta,sizeof colors/sizeof colors[0]);
            applyRing();
            break;
        case Page::Viewer:
            block=constrain(block+delta,0,int((std::max(size_t(1),entries[fileItem].bytes)-1)/blockSize));
            readBlock();
            break;
        case Page::Radio: {
            const int next = wrap(channel, delta, channelCount);
            if (next != channel) {
                channel = next;
                tuneRadio();
            }
            break;
        }
        case Page::Wifi:
            if (!networks.empty()) wifiItem = constrain(wifiItem + delta, 0, int(networks.size()) - 1);
            break;
        case Page::Bluetooth:
            if (!devices.empty()) bleItem = constrain(bleItem + delta, 0, int(devices.size()) - 1);
            break;
        case Page::Files:
            if (directoryOk && !entries.empty()) {
                fileItem = constrain(fileItem + delta, 0, int(entries.size()) - 1);
                fileNotice = "";
            }
            break;
        case Page::Script: console.top = constrain(console.top + delta, 0, lastConsolePage()); break;
        case Page::Settings:
            if (editing) {
                brightness = constrain(brightness + delta, 0, brightnessCount - 1);
                board::setBrightness(brightnessLevels[brightness]);
            } else {
                setting = wrap(setting, delta, 2);
            }
            break;
        default: break;
    }
}

void drawRadio() {
    frame("Turn: band    OK: restart    Back: menu");
    char caption[32];
    snprintf(caption, sizeof(caption), "%s MHz", channels[channel].name);
    char stats[32] = "";
    if (radioReady && samplesTaken)
        snprintf(stats, sizeof(stats), "%d dBm   peak %d", rssi, peak);
    ui::pairLine(30, caption, stats, 4);
    if (!radioReady) {
        ui::label("CC1101 unavailable. Press OK to retry.", 12, 79);
        return;
    }
    auto &view = ui::canvas();
    view.fillRoundRect(10, 59, 300, 82, 4, ui::panel);
    view.drawRect(10,59,300,82,ui::text);
    for (int y : {69, 97, 125}) for(int x=50;x<305;x+=6) view.drawPixel(x,y,ui::text);
    ui::label("-35", 15, 62, 1, ui::muted);
    ui::label("-110", 15, 124, 1, ui::muted);
    const int first = (sampleHead - samplesTaken + sampleCount) % sampleCount;
    for (int i = 0; i < samplesTaken; ++i) {
        const int value = samples[(first + i) % sampleCount];
        const int height = map(constrain(value, -110, -35), -110, -35, 1, 62);
        view.fillRect(306 - 2 - (samplesTaken - 1 - i) * 2, 131 - height, 1, height, ui::amber);
    }
}

void drawWifi() {
    frame("Turn: list    OK: rescan    Back: menu");
    if (scan == Scan::Running) ui::label("Listening for 2.4 GHz beacons...", 12, 74);
    else if (scan == Scan::Error) ui::label("Scan failed. Press OK to retry.", 12, 74);
    else if (networks.empty()) ui::label("No visible networks found.", 12, 74);
    else {
        const int top = (wifiItem / 4) * 4;
        char status[32];
        snprintf(status, sizeof(status), "%d / %u%s", wifiItem + 1, unsigned(networks.size()),
                 networksTruncated ? "+" : "");
        ui::pairLine(29, "Nearby access points", status);
        for (int row = 0; row < 4 && top + row < int(networks.size()); ++row) {
            const auto &ap = networks[top + row];
            snprintf(status, sizeof(status), "CH %d / %d dBm", ap.channel, ap.dbm);
            ui::row(49 + row * 24, ap.name.c_str(), status, top + row == wifiItem);
        }
    }
}

void drawBle() {
    frame("Turn: list    OK: rescan    Back: menu");
    if (bleStatus == ble::Status::Running) ui::label("Listening for BLE advertisements...", 12, 74);
    else if (bleStatus == ble::Status::Error) ui::label("Scan failed. Press OK to retry.", 12, 74);
    else if (devices.empty()) ui::label("No nearby BLE devices found.", 12, 74);
    else {
        char status[24];
        snprintf(status, sizeof(status), "%d / %u", bleItem + 1, unsigned(devices.size()));
        ui::pairLine(29, "Nearby devices", status);
        const int top = (bleItem / 4) * 4;
        for (int row = 0; row < 4 && top + row < int(devices.size()); ++row) {
            const auto &device = devices[top + row];
            snprintf(status, sizeof(status), "%d dBm", device.dbm);
            ui::row(49 + row * 24, device.name.c_str(), status, top + row == bleItem);
        }
    }
}

void drawFiles() {
    frame(scriptsOnly ? "Turn: scripts    OK: open    Back: up" : "Turn: list    OK: open    Back: up");
    if (!directoryOk) {
        ui::label(mounted ? "Cannot open folder. OK: remount." : "No card mounted. OK: retry.", 12, 74);
        return;
    }
    const char *path = fileNotice.isEmpty() ? directory.c_str() : fileNotice.c_str();
    if (entries.empty()) {
        ui::clipped(path, 12, 29, 296);
        ui::label(scriptsOnly ? "No .js files here. OK: refresh." : "Folder is empty. OK: refresh.", 12, 74);
        return;
    }
    char status[24];
    snprintf(status, sizeof(status), "%d / %u%s", fileItem + 1, unsigned(entries.size()), listTruncated ? "+" : "");
    ui::pairLine(29, path, status);
    const int top = (fileItem / 4) * 4;
    for (int row = 0; row < 4 && top + row < int(entries.size()); ++row) {
        const auto &entry = entries[top + row];
        ui::row(49 + row * 24, entry.name.c_str(), entry.directory ? "DIR" : "FILE", top + row == fileItem);
    }
}

void drawFileInfo() {
    const auto &entry = entries[fileItem];
    char size[32];
    snprintf(size, sizeof(size), "%lu bytes", static_cast<unsigned long>(entry.bytes));
    frame(isScript(entry.name) ? "OK: run script    Back: files" : "OK: view    Back: files");
    ui::row(42, entry.name.c_str(), "", true);
    ui::label("Size", 12, 76);
    ui::right(size, 308, 76, 2, ui::text);
    ui::clipped(directory.c_str(), 12, 104, 294, ui::muted);
}

void drawScript() {
    frame(console.running ? "Back: stop" : "Turn: scroll    OK: rerun    Back: file");
    ui::pairLine(29, entries[fileItem].name.c_str(), console.status);
    ui::canvas().fillRoundRect(10, 52, 300, 88, 4, ui::panel);
    const int count = consoleLineCount();
    if (!count) ui::label("No output", 18, 60, 1, ui::muted);
    const int first = (console.current - console.count + 1 + consoleRows) % consoleRows;
    for (int row = 0; row < visibleConsoleLines && console.top + row < count; ++row) {
        const int index = (first + console.top + row) % consoleRows;
        ui::clipped(console.lines[index], 18, 60 + row * 12, 284, ui::text, 1);
    }
}

void drawDiagnostics() {
    frame("OK: recheck NFC    Back: menu");
    char value[32];
    ui::row(35, "PN532 / I2C 0x24", nfcFound ? "ACK" : "No response", false);
    snprintf(value, sizeof(value), "%lu edges / 200 ms", static_cast<unsigned long>(irRate));
    ui::row(61, "IR receiver", value, false);
    if (battery.millivolts < 0) strcpy(value, "Unavailable");
    else snprintf(value, sizeof(value), "%d mV", battery.millivolts);
    ui::row(87, "Battery voltage", value, false);
    snprintf(value, sizeof(value), "%u KiB", unsigned(ESP.getFreeHeap() / 1024));
    ui::row(113, "Free heap", value, false);
}

void drawSettings() {
    char value[16];
    snprintf(value, sizeof(value), "%u%%", brightnessLevels[brightness]);
    frame(editing ? "Turn: adjust    OK: save    Back: cancel" : "Turn: option    OK: edit / toggle    Back: menu");
    ui::row(42, editing ? "Brightness (preview)" : "Brightness", value, setting == 0);
    ui::row(71, "Encoder direction", reverseDial ? "Reverse" : "Normal", setting == 1);
    ui::label(prefsReady ? "Settings are saved on the device." : "Storage unavailable: session only.",
              12, 111, 2, ui::muted);
}

void sleepDevice() {
    sleepRequested = sleepArmed = false;
    if (!board::prepareWake()) {
        frame("Release Back and try again");
        ui::label("Sleep cancelled", 24, 58, 4);
        ui::flush();
        delay(1100);
        dirty = true;
        return;
    }
    if (micActive) sensors::endMic();
    if (ring) sensors::setRing(0,0,0);
    radio.sleep();
    stopWifi();
    ble::stop();
    if (mounted) SD.end();
    board::setBrightness(0);
    ui::display.writecommand(TFT_SLPIN);
    delay(120);
    board::enterDeepSleep();
}

void render(uint32_t now) {
    if (sleepArmed) {
        frame("Release Back to sleep");
        ui::label("Deep sleep ready", 24, 48, 4, ui::amber);
        ui::label("Press Back again to wake", 24, 96);
        ui::flush();
        return;
    }
    switch (page) {
        case Page::Home:
            frame("OK: apps    Hold Back: sleep");
            ui::home(now);
            break;
        case Page::Menu:
            frame("Turn: select    OK: open    Back: home");
            ui::menu(menuItem);
            break;
        case Page::Viewer: drawViewer(); break;
        case Page::Nfc:
            frame("OK: check tag    Back: menu");
            ui::label("ISO 14443-A",12,43,4);
            ui::clipped(tagStatus.c_str(),12,94,296);
            break;
        case Page::Infrared: {
            frame("OK: clear    Back: menu");
            char msg[48];
            if(!irCount) ui::label("Press a button on an NEC remote",12,70);
            else {
                snprintf(msg,sizeof msg,"Command  %02X",unsigned(irCode>>16)&255);
                ui::label(msg,12,49,4);
                snprintf(msg,sizeof msg,"Address bytes %02X %02X   /   Frames %u",
                         unsigned(irCode)&255,unsigned(irCode>>8)&255,unsigned(irCount));
                ui::label(msg,12,94);
            }
            break;
        }
        case Page::Ring:
            frame("Turn: color    OK: off    Back: keep");
            for(int i=0;i<4;i++) {
                int idx = (ring+i+6)%7;
                ui::row(36+26*i,colors[idx].name,idx==ring?(ringOk?"Selected":"Driver error"):"",idx==ring);
            }
            break;
        case Page::Mic: {
            frame("OK: clear peak    Back: stop");
            if(!micActive) { ui::label("Microphone unavailable",12,70); break; }
            char msg[40];
            snprintf(msg,sizeof msg,"%d dBFS",level);
            char peakText[24];
            snprintf(peakText,sizeof peakText,"Peak: %d dBFS",maxLevel);
            ui::pairLine(41,msg,peakText,4);
            for(int i=0;i<32;i++) {
                if(i*3<level+96) ui::canvas().fillRect(16+i*9,85,7,32,ui::text);
                else ui::canvas().drawRect(16+i*9,85,7,32,ui::text);
            }
            ui::label("-96",16,126,1);
            ui::right("0",304,126,1);
            break;
        }
        case Page::Clock: {
            frame(running?"OK: pause    Back: menu":"OK: start    Turn: reset    Back: menu");
            uint32_t t=elapsed+(running?now-started:0);
            char msg[32];
            snprintf(msg,sizeof msg,"%02lu:%02lu:%02lu.%lu",t/3600000UL,t/60000UL%60,t/1000UL%60,t/100UL%10);
            ui::centeredPixels(msg,160,68,4,296);
            break;
        }
        case Page::Bus:
            frame("Turn: list    OK: rescan    Back: menu");
            if(!addressCount) ui::label("No devices found",12,68);
            for(int i=addressIndex/4*4;i<addressCount && i<addressIndex/4*4+4;i++) {
                int a=addresses[i];
                char buf[12];
                snprintf(buf,sizeof buf,"0x%02X",a);
                ui::row(38+i%4*26,buf,a==0x24?"PN532":a==0x55?"Battery gauge":a==0x6b?"Charger":"ACK",i==addressIndex);
            }
            break;
        case Page::Radio: drawRadio(); break;
        case Page::Wifi: drawWifi(); break;
        case Page::Bluetooth: drawBle(); break;
        case Page::Files: drawFiles(); break;
        case Page::FileInfo: drawFileInfo(); break;
        case Page::Script: drawScript(); break;
        case Page::Diagnostics: drawDiagnostics(); break;
        case Page::Settings: drawSettings(); break;
        case Page::About:
            frame("Back: menu");
            ui::label("EMBER 0.3.3", 12, 38, 4, ui::amber);
            ui::label("LilyGO T-Embed CC1101 / ESP32-S3", 12, 68);
            ui::label("Hardware layer adapted from Bruce 1.17", 12, 89);
            ui::label("AGPL-3.0 / see LICENSE", 12, 111, 2, ui::muted);
            break;
    }
    ui::flush();
}
}

void setup() {
    board::begin();
    WiFi.persistent(false);
    WiFi.setAutoReconnect(false);
    prefsReady = prefs.begin("ember", false);
    if (prefsReady) {
        const int stored = prefs.getUChar("bright", brightness);
        if (stored < brightnessCount) brightness = stored;
        reverseDial = prefs.getBool("reverse", false);
    }
    savedBrightness = brightness;
    ui::begin();
    board::beginBacklight();
    battery = board::readBattery();
    render(millis());
    board::setBrightness(brightnessLevels[brightness]);
}

void loop() {
    const uint32_t now = millis();
    const auto input = board::readInput();
    updateSleepRequest(input.back);
    const bool backTapped = input.back == board::BackAction::Tap;
    if (backTapped) goBack();
    else if (input.back == board::BackAction::None) {
        if (input.select) select();
        else if (input.steps) move(reverseDial ? -input.steps : input.steps);
    }
    if (sleepRequested) {
        sleepDevice();
        return;
    }
    dirty |= backTapped || input.select || input.steps != 0;

    static uint32_t batteryAt = 0;
    if (now - batteryAt >= 2500) {
        batteryAt = now;
        battery = board::readBattery();
        dirty = true;
    }
    const uint32_t tick = millis();
    if (page == Page::Infrared && sensors::readIR(irCode)) {
        ++irCount;
        dirty = true;
    }
    static uint32_t meterAt = 0;
    if (tick-meterAt >= 50) {
        meterAt = tick;
        if (page == Page::Mic && micActive) {
            level = sensors::micLevel();
            maxLevel = std::max(level,maxLevel);
            dirty = true;
        }
        if (page == Page::Clock && running) dirty = true;
    }
    if (page == Page::Radio && radioReady && tick - radioAt >= 50) {
        radioAt = tick;
        radioReady = radio.readRssi(rssi);
        if (radioReady) {
            peak = std::max(peak, rssi);
            samples[sampleHead] = rssi;
            sampleHead = (sampleHead + 1) % sampleCount;
            samplesTaken = std::min(samplesTaken + 1, sampleCount);
        }
        dirty = true;
    } else if (page == Page::Wifi) {
        updateWifi(tick);
    } else if (page == Page::Bluetooth && bleStatus == ble::Status::Running) {
        bleStatus = ble::update(devices);
        dirty |= bleStatus != ble::Status::Running;
    }
    static uint32_t statusAt = 0;
    if (tick - statusAt >= 200) {
        statusAt = tick;
        if (page == Page::Diagnostics) {
            const uint32_t next = irEdges;
            irRate = next - lastIrEdges;
            lastIrEdges = next;
        }
        dirty |= page == Page::Home || page == Page::Diagnostics;
    }
    static uint32_t drawAt = 0;
    if (dirty && tick - drawAt >= 33) {
        drawAt = tick;
        dirty = false;
        render(millis());
    }
    delay(2);
}
