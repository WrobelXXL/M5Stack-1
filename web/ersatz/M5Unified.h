#pragma once
// Ersatz für das M5Stack-Gerät: Bild, Ton und Tasten gehen über die API an den Browser
#include <Arduino.h>
#include <atomic>
#include <vector>
#include <lgfx/v1/platforms/common.hpp>
#include <lgfx/v1/LGFXBase.hpp>
#include <lgfx/v1/LGFX_Sprite.hpp>
using namespace lgfx::textdatum;

struct M5Canvas : lgfx::LGFX_Sprite { using lgfx::LGFX_Sprite::LGFX_Sprite; };

struct Anzeige : M5Canvas {            // Display = Bildpuffer; was sich ändert, wird verschickt
  void setBrightness(uint8_t h);
  // Fotos gehen unverändert an den Browser, im Bildpuffer bleibt an der Stelle ein Loch (siehe bruecke.h)
  bool drawJpg(const uint8_t* d, uint32_t n, int x, int y, int b, int h, int, int, float sx, float sy, textdatum_t);
  void readRect(int x, int y, int b, int h, uint16_t* ziel);
  void sleep() {}
  void wakeup() {}
};

struct Taste {
  bool isPressed() const { return unten; }
  bool wasPressed() const { return gewechselt && unten; }
  bool wasReleased() const { return gewechselt && !unten; }
  bool unten = false, gewechselt = false;
};

struct Lautsprecher {
  void setVolume(uint8_t v) { laut = v; }
  std::atomic<uint8_t> laut{204};
  void end() { stop(0); }
  void stop(uint8_t kanal);
  int isPlaying(uint8_t kanal);        // Blöcke, die noch laufen oder warten
  bool playRaw(const int16_t* d, size_t n, uint32_t rate, bool stereo, uint32_t oft, int kanal);
};

namespace m5 {
  enum class charge_state_t { unknown, full };
  struct Power_Class {                 // kein Akku: -1 blendet die Anzeige aus, "voll" heißt am Kabel
    enum is_charging_t { is_discharging, is_charging };
    struct { void setPowerBoostKeepOn(bool) {} void setChargeCurrent(int, void*) {} } Ip5306;
    int getBatteryLevel() { return -1; }
    is_charging_t isCharging() { return is_discharging; }
    charge_state_t getChargeState() { return charge_state_t::full; }
    void powerOff() { esp_restart(); }
  };
}

struct M5Klasse {
  struct Einstellung { int serial_baudrate; };
  Einstellung config() { return {}; }
  void begin(const Einstellung&);
  void update();                       // höchstens ein Wechsel je Taste, damit kein kurzer Druck verloren geht
  Anzeige Display;
  Lautsprecher Speaker;
  m5::Power_Class Power;
  Taste BtnA, BtnB, BtnC;
  struct { int readRegister8(int, int, int) { return 0; } } In_I2C;
};
extern M5Klasse M5;
