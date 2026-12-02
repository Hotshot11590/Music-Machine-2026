// MusicMachineWiFi.h: sends this board's notes straight to the Music Machine over Wi-Fi.
// No laptop needed: power the board (USB charger or battery) and it joins the Wi-Fi by itself.
// It still prints to USB serial exactly as before, so your Processing sketch keeps working too.
//
// HOW TO ADD IT TO YOUR BOARD CODE (the ready copies in this folder already have it):
//   1. Put this file next to your .ino (it shows up as a tab in the Arduino IDE).
//   2. Set MM_INSTRUMENT and MM_PLAYER below.
//   3. At the top of your .ino:      #include "MusicMachineWiFi.h"
//   4. Last line of setup():         mmBegin();
//   5. Where a note starts:          mmHit(lane, midiNote, velocity);   (midiNote -1 = no pitch, velocity 0.0 to 1.0)
//      Where a held note stops:      mmRelease(lane);
//
// Wi-Fi notes:
//   - The ESP32 only does 2.4 GHz Wi-Fi with a normal password (not a school login page).
//   - With Wi-Fi on, analogRead() only works on ADC1 pins (32-39 on the Feather: A2, A3, A4, 32, 33...).
//     digitalRead, touchRead and pulseIn work on any pin.
//
// Messages (OSC over UDP, port 8000), the same as the Processing tab sends:
//   /mm/<instrument>/hit int lane, int midiNote, float velocity
//   /mm/<instrument>/release int lane
//   /mm/<instrument>/hello string player, string "board"   (once a second)
// The Music Machine answers /mm/welcome, and from then on the board sends straight to it.

#pragma once
#include <WiFi.h>
#include <WiFiUdp.h>

// ---------- SETTINGS ----------
#define MM_INSTRUMENT "shaker"         // your instrument id (lowercase): drums, bass, lights, theremin, piano, viola, violin, shaker
#define MM_PLAYER     "Romell McKenzie"    // shown on the big screen

// Wi-Fi networks to try, in order. The first is the Music Machine hotspot (see SETUP_DAY.md).
static const char* MM_WIFI[][2] = {
  { "MusicMachine", "rainbowroad" },
  { "", "" },   // optional second network: { "name", "password" }
};

#define MM_PORT       8000           // the Music Machine listens here
#define MM_LED_PIN    -1             // a pin with an LED to show the connection (-1 = none; 13 is the Feather's red LED)
#define MM_DEBUG      false          // true = print Wi-Fi status lines starting with "# " to Serial
// ------------------------------

static WiFiUDP           mmUdp;
static SemaphoreHandle_t mmLock = nullptr;
static IPAddress         mmServer;
static volatile bool     mmHaveServer = false;
static volatile unsigned long mmLastWelcome = 0;
static volatile bool     mmUdpReady = false;

// ---- OSC packing ----
static int mmPutString(uint8_t* buf, int pos, const char* s) {
  int len = strlen(s);
  memcpy(buf + pos, s, len);
  pos += len;
  int pad = 4 - (len % 4);
  for (int i = 0; i < pad; i++) buf[pos++] = 0;
  return pos;
}

static int mmPutInt(uint8_t* buf, int pos, int32_t v) {
  uint32_t u = (uint32_t)v;
  buf[pos] = u >> 24; buf[pos + 1] = u >> 16; buf[pos + 2] = u >> 8; buf[pos + 3] = u;
  return pos + 4;
}

static int mmPutFloat(uint8_t* buf, int pos, float f) {
  int32_t v;
  memcpy(&v, &f, 4);
  return mmPutInt(buf, pos, v);
}

static void mmSendPacket(const uint8_t* buf, int len) {
  if (!mmUdpReady || WiFi.status() != WL_CONNECTED) return;
  // Until the Music Machine answers, send to everyone on the network (broadcast).
  IPAddress to = mmHaveServer ? mmServer : WiFi.broadcastIP();
  xSemaphoreTake(mmLock, portMAX_DELAY);
  mmUdp.beginPacket(to, MM_PORT);
  mmUdp.write(buf, len);
  mmUdp.endPacket();
  xSemaphoreGive(mmLock);
}

static void mmAddress(char* out, const char* what) {
  snprintf(out, 64, "/mm/%s/%s", MM_INSTRUMENT, what);
}

// A note started. lane = which button/pad/string (0, 1, 2 ...), midiNote = pitch (-1 = none), velocity 0.0 to 1.0.
void mmHit(int lane, int midiNote, float velocity) {
  uint8_t buf[96];
  char addr[64];
  mmAddress(addr, "hit");
  int p = mmPutString(buf, 0, addr);
  p = mmPutString(buf, p, ",iif");
  p = mmPutInt(buf, p, lane);
  p = mmPutInt(buf, p, midiNote);
  p = mmPutFloat(buf, p, constrain(velocity, 0.0f, 1.0f));
  mmSendPacket(buf, p);
}

// A held note stopped.
void mmRelease(int lane) {
  uint8_t buf[80];
  char addr[64];
  mmAddress(addr, "release");
  int p = mmPutString(buf, 0, addr);
  p = mmPutString(buf, p, ",i");
  p = mmPutInt(buf, p, lane);
  mmSendPacket(buf, p);
}

// true once the Music Machine has answered (and keeps answering).
bool mmConnected() {
  return mmHaveServer && millis() - mmLastWelcome < 5000;
}

// Debounced button edges for up to 16 buttons: returns 1 just pressed, -1 just released, 0 otherwise.
int mmEdge(int slot, bool down) {
  static bool state[16];
  static unsigned long changed[16];
  if (slot < 0 || slot >= 16 || down == state[slot] || millis() - changed[slot] < 25) return 0;
  state[slot] = down;
  changed[slot] = millis();
  return down ? 1 : -1;
}

static void mmLog(const char* msg) {
  if (MM_DEBUG) { Serial.print("# "); Serial.println(msg); }
}

// Background task: joins Wi-Fi (and rejoins if it drops), says hello once a second, listens for the welcome.
static void mmTask(void*) {
  const int networks = sizeof(MM_WIFI) / sizeof(MM_WIFI[0]);
  int net = -1;
  unsigned long tryStart = 0, lastHello = 0;
  uint8_t buf[128];
  for (;;) {
    unsigned long now = millis();
    if (WiFi.status() != WL_CONNECTED) {
      mmUdpReady = false;
      mmHaveServer = false;
      if (net < 0 || now - tryStart > 10000) {   // try the next network every 10 s
        for (int k = 0; k < networks; k++) {
          net = (net + 1) % networks;
          if (strlen(MM_WIFI[net][0]) > 0) break;
        }
        WiFi.disconnect();
        WiFi.begin(MM_WIFI[net][0], MM_WIFI[net][1]);
        tryStart = now;
        if (MM_DEBUG) { Serial.print("# Wi-Fi: joining "); Serial.println(MM_WIFI[net][0]); }
      }
    } else if (!mmUdpReady) {
      xSemaphoreTake(mmLock, portMAX_DELAY);
      mmUdp.begin(MM_PORT + 1);
      xSemaphoreGive(mmLock);
      mmUdpReady = true;
      if (MM_DEBUG) { Serial.print("# Wi-Fi: connected, my IP is "); Serial.println(WiFi.localIP()); }
    } else {
      if (now - lastHello >= 1000) {
        lastHello = now;
        char addr[64];
        mmAddress(addr, "hello");
        int p = mmPutString(buf, 0, addr);
        p = mmPutString(buf, p, ",ss");
        p = mmPutString(buf, p, MM_PLAYER);
        p = mmPutString(buf, p, "board");
        mmSendPacket(buf, p);
        if (mmHaveServer && now - mmLastWelcome > 5000) {
          mmHaveServer = false;   // Music Machine went quiet: go back to broadcasting
          mmLog("Music Machine: lost, searching");
        }
      }
      xSemaphoreTake(mmLock, portMAX_DELAY);
      int size = mmUdp.parsePacket();
      int n = size > 0 ? mmUdp.read(buf, sizeof(buf) - 1) : 0;
      IPAddress from = mmUdp.remoteIP();
      xSemaphoreGive(mmLock);
      if (n > 0) {
        buf[n] = 0;
        if (strncmp((char*)buf, "/mm/welcome", 11) == 0) {
          if (!mmHaveServer && MM_DEBUG) { Serial.print("# Music Machine: connected at "); Serial.println(from); }
          mmServer = from;
          mmHaveServer = true;
          mmLastWelcome = millis();
        } else if (strncmp((char*)buf, "/mm/unknown", 11) == 0) {
          mmLog("Music Machine: it doesn't know MM_INSTRUMENT, check the spelling");
        }
      }
    }
#if MM_LED_PIN >= 0
    // LED: blinking = looking for the Music Machine, solid = connected.
    digitalWrite(MM_LED_PIN, mmConnected() ? HIGH : ((now / 250) % 2 ? HIGH : LOW));
#endif
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// Call once, at the end of setup().
void mmBegin() {
  mmLock = xSemaphoreCreateMutex();
#if MM_LED_PIN >= 0
  pinMode(MM_LED_PIN, OUTPUT);
#endif
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);         // power saving adds delay to every note
  WiFi.setAutoReconnect(true);
  xTaskCreatePinnedToCore(mmTask, "MusicMachine", 4096, nullptr, 1, nullptr, 0);
}
