#pragma once
#include <WiFi.h>
#include <WiFiClientSecure.h>

#define HTTPC_ERROR_CONNECTION_REFUSED (-1)
#define HTTPC_ERROR_SEND_FAILED        (-2)
#define HTTPC_ERROR_CONNECTION_LOST    (-5)
#define HTTPC_ERROR_READ_TIMEOUT       (-11)

class HTTPClient {
  WiFiClient* client = nullptr;
  String host, pfad, kopf;
  uint16_t port = 0;
  bool halten = false, http10 = false, stueckweise = false;
  unsigned long frist = 5000;
  int groesse = -1;
  uint64_t anfang = 0;                 // Zählerstand des Clients am Beginn des Inhalts
  std::vector<std::pair<std::string, std::string>> gesammelt;
  int frage(const char* art, const String* inhalt);
  int liesKopf();
public:
  ~HTTPClient() { end(); }
  void setConnectTimeout(int) {}
  bool begin(WiFiClient& c, const String& host, uint16_t port, const String& pfad, bool https);
  void end();
  void setReuse(bool an) { halten = an; }
  void setTimeout(unsigned long ms) { frist = ms; if (client) client->setTimeout(ms); }
  void useHTTP10(bool an) { http10 = an; }
  void addHeader(const String& name, const String& wert) { kopf += name + ": " + wert + "\r\n"; }
  void collectHeaders(const char* namen[], size_t n) { gesammelt.clear(); for (size_t i = 0; i < n; i++) gesammelt.push_back({ namen[i], "" }); }
  String header(const char* name);
  int GET() { return frage("GET", nullptr); }
  int POST(const String& inhalt) { return frage("POST", &inhalt); }
  int getSize() { return groesse; }
  bool connected() { return client && client->connected(); }
  WiFiClient& getStream() { return *client; }
  WiFiClient* getStreamPtr() { return client; }
  String getString();
  static String errorToString(int code);
};
