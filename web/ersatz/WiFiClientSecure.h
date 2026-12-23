#pragma once
#include <WiFi.h>

class WiFiClientSecure : public WiFiClient {
  struct ssl_st* ssl = nullptr;
  bool handschlag(const char* host) override;
  int empfange(uint8_t* ziel, size_t n) override;
  int sende(const uint8_t* d, size_t n) override;
public:
  ~WiFiClientSecure() override { WiFiClientSecure::stop(); }
  void setInsecure() {}                // Kameras und Frigate haben selbst signierte Zertifikate
  void stop() override;
};
