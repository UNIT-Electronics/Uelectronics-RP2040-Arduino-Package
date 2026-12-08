/*
  UNIT Electronics - Pulsar RP2350A
  USB Web Sound Meter

  A sound level meter with its own web page. The Pulsar listens with
  its ICS-41350 microphone and shows how loud the room is, in dB:
  - On the web page, laid out like a handheld meter: the level on an
    LCD-style display, A or Z frequency weighting, FAST or SLOW
    response, MAX/MIN hold, Leq (average), peak and the last 30 s.
  - On the NeoPixels, like the VU meter of a stereo: green from 45 dB,
    yellow from 65 dB, red from 80 dB.

  The Pulsar shows up on the computer as a USB network adapter and
  serves the page itself. Nothing has to be installed: Windows 11,
  macOS and Linux have the USB network driver built in (USB NCM).

    1. Upload the sketch and wait a few seconds.
    2. Open http://192.168.7.1 in the browser. Type the http:// part:
       some browsers try https:// first, which the Pulsar doesn't serve.

  dBA ("A" weighting) is how noise is usually measured: it hears like
  a person, ignoring low rumble. dBZ ("Z") counts every frequency the
  same. Both are computed on the board.

  This is an approximate meter, not a certified one: the A filter runs
  at 16 kHz, so it is close to the standard up to about 4 kHz, and the
  calibration comes from the microphone's datasheet. To fine-tune it, put a sound meter app
  on your phone right next to the board and adjust "Calibration" on
  the page until both agree. Then write that value in CAL_DB below so
  it is kept after a restart.

  Open the Serial Monitor at 115200 baud to see the status.

  Author: Adrián Rabadán Ortiz
  Copyright (c) 2026 UNIT Electronics
  Released under the MIT License: you may copy, modify and use
  this example in your own projects, commercial or not.
*/

#ifndef ARDUINO_UNIT_PULSAR_RP2350A
#error "This example is intended for the UNIT Pulsar RP2350A."
#endif

#include <Arduino.h>
#include <PDM.h>
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <NCMEthernetlwIP.h>
#include <WebServer.h>
#include <Adafruit_NeoPixel.h>
#include "PanelDhcp.h"
#include "Page.h"

// ============================================================
// Configuration
// ============================================================

// Address of the Pulsar on the USB network
const IPAddress METER_IP(192, 168, 7, 1);
const IPAddress METER_MASK(255, 255, 255, 0);

// dB added to the digital level (dBFS) to get the sound level (dB SPL).
// The ICS-41350 gives -37 dBFS for a 94 dB tone: 94 + 37 = 131.
// Raise it if the board reads lower than a reference meter, lower it
// if it reads higher. The page can change it live.
constexpr float CAL_DB = 131.0f;

// Microphone
constexpr uint32_t MIC_RATE = 16000;
constexpr int MIC_GAIN = 1;             // PDM filter gain; 1 keeps loud sounds from clipping
constexpr bool INVERT_PDM_CLK = true;   // the Pulsar's mic is a RIGHT mic

// One reading every 1/8 s ("fast" response of a sound level meter)
constexpr uint32_t PERIOD_MS = 125;

// NeoPixel VU meter
constexpr float GREEN_DB = 45;
constexpr float YELLOW_DB = 65;
constexpr float RED_DB = 80;
constexpr float LED_RANGE_DB = 12;      // each LED goes from off to full over this many dB
constexpr uint8_t LED_LEVEL = 50;       // NeoPixel brightness (0..255)

// ============================================================
// Network, web server and LEDs
// ============================================================

NCMEthernetlwIP eth;
WebServer server(80);
panel_dhcp_t dhcp;
Adafruit_NeoPixel pixels(NUM_NEOPIXEL, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

// ============================================================
// Microphone: the PDM interrupt adds up the energy of each sample
// ============================================================

volatile double sumSqZ = 0;   // energy without weighting
volatile double sumSqA = 0;   // energy after the A-weighting filter
volatile uint32_t count = 0;
volatile int16_t peakAbs = 0;
int32_t dcLevel = 0;    // the mic's DC offset, in 1/256 units
bool micOk = false;

// A-weighting filter for 16 kHz: three biquads (b0, b1, b2, a1, a2),
// designed with the bilinear transform, 0 dB at 1 kHz
struct Biquad {
    float b0, b1, b2, a1, a2;
    float s1 = 0, s2 = 0;

    float run(float x) {
        const float y = b0 * x + s1;
        s1 = b1 * x - a1 * y + s2;
        s2 = b2 * x - a2 * y;
        return y;
    }
};

Biquad aWeight[3] = {
    {5.290927743e-01f, -1.058185549e+00f, 5.290927743e-01f, -1.983886757e+00f, 9.839516664e-01f},
    {1.0f, -2.0f, 1.0f, -1.705509634e+00f, 7.159875753e-01f},
    {1.0f, 2.0f, 1.0f, 8.215638180e-01f, 1.687417768e-01f},
};

void onPdmData() {

    int16_t block[128];
    const int n = PDM.read(block, sizeof(block)) / sizeof(int16_t);

    float sz = 0;
    float sa = 0;
    int16_t pk = peakAbs;

    for (int i = 0; i < n; i++) {
        // Remove the DC offset with a very slow high-pass filter
        const int32_t x = block[i] * 256;
        dcLevel += (x - dcLevel) / 1024;
        const int32_t y = (x - dcLevel) / 256;
        sz += static_cast<float>(y) * y;
        float a = y;
        for (Biquad &q : aWeight) {
            a = q.run(a);
        }
        sa += a * a;
        const int16_t m = static_cast<int16_t>(min(abs(y), 32767));
        if (m > pk) {
            pk = m;
        }
    }

    sumSqZ = sumSqZ + sz;
    sumSqA = sumSqA + sa;
    count = count + n;
    peakAbs = pk;
}

bool startMicrophone() {

    PDM.onReceive(onPdmData);
    PDM.setGain(MIC_GAIN);

    if (PDM.begin(1, MIC_RATE) != 1) {
        return false;
    }

    if (INVERT_PDM_CLK) {
        gpio_set_outover(PIN_MIC_CLK, GPIO_OVERRIDE_INVERT);
    }

    irq_set_priority(DMA_IRQ_0, PICO_HIGHEST_IRQ_PRIORITY);
    return true;
}

// ============================================================
// Level
// ============================================================

float calDb = CAL_DB;
float levelDb = 0;      // last reading, dB SPL, Z weighting (all frequencies alike)
float levelDbA = 0;     // last reading, dB SPL, A weighting
float peakDbfs = -90;   // loudest sample of the last reading, dBFS (100 % = 0)
uint32_t readings = 0;  // how many readings so far (the page uses it to skip repeats)

void measure() {

    static uint8_t skip = 4;   // the first readings carry the filter start-up

    noInterrupts();
    const double sz = sumSqZ;
    const double sa = sumSqA;
    const uint32_t n = count;
    const int16_t pk = peakAbs;
    sumSqZ = 0;
    sumSqA = 0;
    count = 0;
    peakAbs = 0;
    interrupts();

    if (n == 0) {
        return;
    }
    if (skip) {
        skip--;
        return;
    }

    // RMS -> dB below full scale (dBFS) -> dB of sound (dB SPL)
    const float rmsZ = sqrtf(static_cast<float>(sz / n));
    const float rmsA = sqrtf(static_cast<float>(sa / n));
    levelDb = 20.0f * log10f(max(rmsZ, 0.5f) / 32768.0f) + calDb;
    levelDbA = 20.0f * log10f(max(rmsA, 0.5f) / 32768.0f) + calDb;
    peakDbfs = 20.0f * log10f(max<float>(pk, 1) / 32768.0f);
    readings++;
}

// LED brightness: 0 below its threshold, full LED_RANGE_DB above it
uint8_t ledLevel(float db, float threshold) {
    return constrain((db - threshold) / LED_RANGE_DB, 0.0f, 1.0f) * LED_LEVEL;
}

void showOnLeds() {
    const uint8_t g = ledLevel(levelDbA, GREEN_DB);
    const uint8_t y = ledLevel(levelDbA, YELLOW_DB);
    const uint8_t r = ledLevel(levelDbA, RED_DB);
    pixels.setPixelColor(0, pixels.Color(0, g, 0));
    pixels.setPixelColor(1, pixels.Color(y, y * 7 / 10, 0));
    pixels.setPixelColor(2, pixels.Color(r, 0, 0));
    pixels.show();
}

// ============================================================
// Web pages
// ============================================================

uint32_t lastRequestMs = 0;

void handleRoot() {
    server.send(200, "text/html", PAGE);
}

// GET /level?cal=131 : the last reading, A and Z (and optionally a new calibration)
void handleLevel() {

    if (server.hasArg("cal")) {
        calDb = constrain(server.arg("cal").toFloat(), 90.0f, 170.0f);
    }

    char json[140];
    snprintf(json, sizeof(json),
             "{\"a\":%.1f,\"z\":%.1f,\"peak\":%.1f,\"n\":%lu,\"cal\":%.1f,\"mic\":%s}",
             levelDbA, levelDb, peakDbfs, static_cast<unsigned long>(readings), calDb,
             micOk ? "true" : "false");

    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
    lastRequestMs = millis();
}

void handleNotFound() {
    server.send(404, "text/plain", "Not found");
}

// ============================================================
// Setup
// ============================================================

void setup() {

    pinMode(LED_BUILTIN, OUTPUT);
    Serial.begin(115200);

    pixels.begin();
    pixels.clear();
    pixels.show();

    micOk = startMicrophone();

    // Fixed address: the Pulsar is the "router" of this tiny network
    eth.config(METER_IP, METER_IP, METER_MASK);

    if (!eth.begin()) {
        while (true) {
            Serial.println("USB network failed to start");
            digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
            delay(100);
        }
    }

    ip_addr_t ip;
    ip_addr_t mask;
    IP_ADDR4(&ip, 192, 168, 7, 1);
    IP_ADDR4(&mask, 255, 255, 255, 0);
    panel_dhcp_init(&dhcp, &ip, &mask, eth.getNetIf());

    server.on("/", handleRoot);
    server.on("/level", handleLevel);
    server.onNotFound(handleNotFound);
    server.begin();
}

// ============================================================
// Loop
// ============================================================

void loop() {

    server.handleClient();

    static uint32_t lastMeasure = 0;
    if (micOk && millis() - lastMeasure >= PERIOD_MS) {
        lastMeasure += PERIOD_MS;
        if (millis() - lastMeasure > PERIOD_MS) {
            lastMeasure = millis();   // fell behind: start counting again
        }
        measure();
        showOnLeds();
    }

    // Built-in LED: on while the page is open, slow blink otherwise
    const bool pageOpen = millis() - lastRequestMs < 1000;
    digitalWrite(LED_BUILTIN, pageOpen || (millis() % 1000) < 100);

    static uint32_t lastReport = 0;
    if (millis() - lastReport >= 2000) {
        lastReport = millis();
        Serial.printf("USB network %s  open http://%s  mic=%s  %.1f dBA  %.1f dBZ (peak %.1f dBFS, cal %.1f)\n",
                      eth.connected() ? "up" : "waiting", eth.localIP().toString().c_str(),
                      micOk ? "ok" : "FAILED", levelDbA, levelDb, peakDbfs, calDb);
    }
}
