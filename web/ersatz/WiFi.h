#pragma once
#include <Arduino.h>
#include <vector>

struct IPAddress {
  uint8_t b[4] = { 0, 0, 0, 0 };
  IPAddress() {}
  IPAddress(uint8_t a, uint8_t c, uint8_t d, uint8_t e) : b{ a, c, d, e } {}
  bool fromString(const String& t);
  String toString() const;
};

class Client : public Stream {
public:
  virtual int connect(const char* host, uint16_t port) = 0;
  virtual uint8_t connected() = 0;
  virtual void stop() = 0;
};

class WiFiClient : public Client {
protected:
  int fd = -1;
  bool ende = false;                   // Gegenseite hat geschlossen
  std::vector<uint8_t> puffer;
  size_t gelesen = 0;                  // so viel vom Puffer ist schon verbraucht
  void fuelle();
  // Verschlüsselung klinkt sich hier ein. Rückgabe wie recv/send: >0 = Bytes, 0 = zu, -1 = später
  virtual bool handschlag(const char*) { return true; }
  virtual int empfange(uint8_t* ziel, size_t n);
  virtual int sende(const uint8_t* d, size_t n);
public:
  uint64_t verbraucht = 0;
  ~WiFiClient() override { WiFiClient::stop(); }
  int connect(const char* host, uint16_t port) override;
  uint8_t connected() override;
  void stop() override;
  int available() override;
  int read() override { uint8_t c; return read(&c, 1) == 1 ? c : -1; }
  int read(uint8_t* ziel, size_t n);
  using Print::write;
  size_t write(const uint8_t* d, size_t n) override;
};

struct WiFiKlasse {                    // der Raspi hängt am Netzwerkkabel: immer verbunden
  int status() { return 3; }
  void begin(const char*, const char*, int = 0, const uint8_t* = nullptr) {}
  int channel() { return 0; }
  uint8_t* BSSID() { return nullptr; }
  void disconnect(bool = false) {}
  void setHostname(const char*) {}
  void mode(int) {}
  void setSleep(bool) {}
  int RSSI() { return 0; }
  IPAddress dnsIP();
  int hostByName(const char* name, IPAddress& ip);
};
#define WL_CONNECTED 3
#define WIFI_STA 1
extern WiFiKlasse WiFi;
