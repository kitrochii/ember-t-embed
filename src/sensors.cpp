// SPDX-License-Identifier: AGPL-3.0-only
#include "sensors.h"
#include "board.h"
#include <Wire.h>
#include <driver/i2s.h>
#include <driver/rmt.h>

namespace {
volatile uint32_t received;
volatile bool ready;
uint32_t lastEdge, dataBits;
int bitIndex;

// Falling edges delimit a complete NEC mark + space, LSB first.
void IRAM_ATTR onIR() {
    uint32_t now = micros(), gap = now - lastEdge;
    lastEdge = now;
    if (gap >= 12400 && gap <= 14500) {
        bitIndex = 0;
        dataBits = 0;
    } else if (bitIndex >= 0) {
        if (gap >= 1800 && gap <= 2700) dataBits |= 1UL << bitIndex;
        else if (gap < 800 || gap > 1450) {
            bitIndex = -1;
            return;
        }
        if (++bitIndex == 32) {
            if (((dataBits >> 16) ^ (dataBits >> 24)) % 256 == 255 && !ready) {
                received = dataBits;
                ready = true;
            }
            bitIndex = -1;
        }
    }
}

constexpr uint8_t addr = board::pn532Address;
bool receive(uint8_t *frame, uint8_t count, uint32_t timeout) {
    uint32_t start = millis();
    do {
        delay(5);
        if (Wire.requestFrom(addr, uint8_t(1)) != 1 || Wire.read() != 1) continue;
        if (Wire.requestFrom(addr, uint8_t(count+1)) != count+1 || Wire.read()!=1) return false;
        for (int i=0; i<count; ++i) frame[i] = Wire.read();
        return true;
    } while (millis()-start < timeout);
    return false;
}

bool command(std::initializer_list<uint8_t> cmd, uint8_t *reply) {
    uint8_t len = cmd.size()+1, sum = 0xd4;
    uint8_t header[] = {0,0,255,len,uint8_t(-len),0xd4};
    Wire.beginTransmission(addr);
    Wire.write(header,sizeof header);
    for (auto v: cmd) {
        Wire.write(v);
        sum += v;
    }
    Wire.write(uint8_t(-sum));
    Wire.write(uint8_t(0));
    if (Wire.endTransmission()) return false;
    constexpr uint8_t ack[] = {0,0,255,0,255,0};
    if (!receive(reply,6,100) || memcmp(reply,ack,6) || !receive(reply,80,400)) return false;
    len = reply[3];
    if (memcmp(reply,ack,3) || len<2 || len>73 || uint8_t(len+reply[4]) ||
        reply[5]!=0xd5 || reply[6]!=*cmd.begin()+1) return false;
    sum=0;
    for(int i=5;i<=5+len;++i) sum+=reply[i];
    return !sum;
}
}

namespace sensors {
bool beginMic() {
    i2s_config_t cfg{};
    cfg.mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM);
    cfg.sample_rate = 16000;
    cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
    cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    cfg.dma_buf_count = 8;
    cfg.dma_buf_len = 200;
    i2s_pin_config_t pins = {-1,-1,39,-1,42};
    if (i2s_driver_install(I2S_NUM_0,&cfg,0,nullptr)!=ESP_OK) return false;
    if (i2s_set_pin(I2S_NUM_0,&pins)==ESP_OK &&
        i2s_set_clk(I2S_NUM_0,16000,I2S_BITS_PER_SAMPLE_16BIT,I2S_CHANNEL_MONO)==ESP_OK) return true;
    endMic();
    return false;
}

void endMic() { i2s_driver_uninstall(I2S_NUM_0); }

int micLevel() {
    int16_t samples[200];
    size_t bytes = 0;
    int peak = 0;
    for (int i=0;i<8;i++) {
        if (i2s_read(I2S_NUM_0,samples,sizeof samples,&bytes,0)!=ESP_OK || !bytes) break;
        for(size_t j=0;j<bytes/2;j++) peak = max(peak,abs(int(samples[j])));
    }
    return peak ? int(20*log10f(peak/32768.f)) : -96;
}

bool setRing(uint8_t red, uint8_t green, uint8_t blue) {
    constexpr auto channel = RMT_CHANNEL_0;
    rmt_config_t cfg = RMT_DEFAULT_CONFIG_TX(GPIO_NUM_14,channel);
    cfg.clk_div = 2; // 25 ns per tick
    if (rmt_config(&cfg)!=ESP_OK || rmt_driver_install(channel,0,0)!=ESP_OK) return false;
    rmt_item32_t wave[8*24];
    uint32_t grb = (green<<16) | (red<<8) | blue;
    for(int i=0;i<8*24;i++) {
        int high = (grb & (1UL<<(23-i%24))) ? 32 : 14;
        wave[i].level0=1;
        wave[i].duration0=high;
        wave[i].level1=0;
        wave[i].duration1=50-high;
    }
    bool ok = rmt_write_items(channel,wave,8*24,true)==ESP_OK;
    delay(1);
    rmt_driver_uninstall(channel);
    return ok;
}

void startIR() {
    ready = false;
    bitIndex = -1;
    lastEdge = micros();
    attachInterrupt(digitalPinToInterrupt(board::irRx),onIR,FALLING);
}
void stopIR() { detachInterrupt(digitalPinToInterrupt(board::irRx)); }
bool readIR(uint32_t &code) {
    if (!ready) return false;
    code = received;
    ready = false;
    return true;
}

String scanTag() {
    uint8_t r[80];
    if (!board::probeI2c(addr) || !command({0x14,1,0x14,0},r) ||
        !command({0x32,5,0xff,1,1},r)) return "PN532 not ready";
    String result = "Read error";
    if (command({0x4a,1,0},r) && r[3]>=3) {
        if (!r[7]) result = "No tag found";
        else if (r[3]>=8 && r[12]<=10 && r[3]>=8+r[12]) {
            char info[58];
            snprintf(info,sizeof info,"ATQA %02X%02X    SAK %02X    UID length %u",
                     r[9],r[10],r[11],r[12]);
            result = info;
        }
    }
    command({0x32,1,0},r); // Turn off RF field between measurements.
    return result;
}
}
