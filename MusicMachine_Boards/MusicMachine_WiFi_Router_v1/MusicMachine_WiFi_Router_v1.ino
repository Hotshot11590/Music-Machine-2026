// MusicMachine_WiFi_Router v1: turns a spare ESP32 into the "MusicMachine" Wi-Fi network.
//
// Use it instead of the laptop's hotspot. Windows can blue-screen (WifiCx.sys) when it runs the
// hotspot and a board drops off and rejoins. With this, the laptop is only a guest on the Wi-Fi.
//
// HOW TO USE IT
//   1. Upload this to a spare ESP32 that is not playing an instrument.
//   2. Turn OFF the laptop's Mobile hotspot, then power this board from any USB charger.
//   3. On the laptop, join the Wi-Fi "MusicMachine", password "rainbowroad". It has no internet; that is fine.
//   4. Start the game and press PLAY. The instrument boards join by themselves and need no changes.
//
// Red LED: blinking = nobody has joined yet, solid = at least one device has.
// Serial Monitor (115200) lists devices as they join and leave.

#include <WiFi.h>
#include <esp_wifi.h>

const char* WIFI_NAME = "MusicMachine";
const char* WIFI_PASS = "rainbowroad";
const int   MAX_DEVICES = 10;      // 9 instruments + the laptop
const int   LED_PIN = 13;          // the Feather's red LED

// Picks the quietest of the three 2.4 GHz channels that don't overlap.
int quietestChannel() {
  const int channels[3] = { 1, 6, 11 };
  long noise[3] = { 0, 0, 0 };
  WiFi.mode(WIFI_STA);
  int found = WiFi.scanNetworks();
  for (int i = 0; i < found; i++) {
    for (int c = 0; c < 3; c++) {
      if (abs(WiFi.channel(i) - channels[c]) <= 3) noise[c] += max(1, WiFi.RSSI(i) + 100);   // stronger = worse
    }
  }
  WiFi.scanDelete();
  int best = 0;
  for (int c = 1; c < 3; c++) if (noise[c] < noise[best]) best = c;
  return channels[best];
}

void onWiFi(WiFiEvent_t event, WiFiEventInfo_t info) {
  const uint8_t* m = nullptr;
  const char* what = "";
  if (event == ARDUINO_EVENT_WIFI_AP_STACONNECTED)         { m = info.wifi_ap_staconnected.mac;    what = "joined"; }
  else if (event == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) { m = info.wifi_ap_stadisconnected.mac; what = "left"; }
  else return;
  Serial.printf("%02X:%02X:%02X:%02X:%02X:%02X %s, %d on the Wi-Fi\n",
                m[0], m[1], m[2], m[3], m[4], m[5], what, WiFi.softAPgetStationNum());
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  WiFi.persistent(false);
  int channel = quietestChannel();
  WiFi.onEvent(onWiFi);
  WiFi.mode(WIFI_AP);
  while (!WiFi.softAP(WIFI_NAME, WIFI_PASS, channel, 0, MAX_DEVICES)) {
    Serial.println("The Wi-Fi did not start, trying again");
    delay(1000);
  }
  esp_wifi_set_ps(WIFI_PS_NONE);   // power saving would make notes late
  Serial.printf("Wi-Fi \"%s\" is on, channel %d, room for %d devices\n", WIFI_NAME, channel, MAX_DEVICES);
}

void loop() {
  digitalWrite(LED_PIN, WiFi.softAPgetStationNum() > 0 || (millis() / 300) % 2 ? HIGH : LOW);
  delay(50);
}
