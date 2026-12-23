// Netzwerk für Linux: Verbindungen, Verschlüsselung (OpenSSL) und HTTP
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <WiFiUdp.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fstream>
#include <sstream>
#include <thread>

WiFiKlasse WiFi;
MdnsKlasse MDNS;
static const bool KEIN_SIGPIPE = (signal(SIGPIPE, SIG_IGN), true);

// ---------- Adressen ----------

bool IPAddress::fromString(const String& t) { return inet_pton(AF_INET, t.c_str(), b) == 1; }
String IPAddress::toString() const { char t[16]; return inet_ntop(AF_INET, b, t, sizeof(t)); }

IPAddress WiFiKlasse::dnsIP() {
  IPAddress ip;
  std::ifstream f("/etc/resolv.conf");
  for (std::string z; std::getline(f, z); ) {
    std::istringstream s(z);
    std::string wort, adresse;
    if (s >> wort >> adresse && wort == "nameserver" && ip.fromString(adresse.c_str())) break;
  }
  return ip;
}

int WiFiKlasse::hostByName(const char* name, IPAddress& ip) {
  addrinfo wunsch{}, *a = nullptr;
  wunsch.ai_family = AF_INET;
  if (getaddrinfo(name, nullptr, &wunsch, &a) || !a) return 0;
  memcpy(ip.b, &((sockaddr_in*)a->ai_addr)->sin_addr, 4);
  freeaddrinfo(a);
  return 1;
}

static sockaddr_in sockAdresse(const IPAddress& ip, uint16_t port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  memcpy(&a.sin_addr, ip.b, 4);
  return a;
}

// ---------- TCP ----------

static bool warte(int fd, short worauf, int ms) {
  pollfd p{ fd, worauf, 0 };
  return poll(&p, 1, ms) > 0;
}

int WiFiClient::connect(const char* host, uint16_t port) {
  stop();
  IPAddress ip;
  if (!ip.fromString(host) && !WiFi.hostByName(host, ip)) return 0;
  fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (fd < 0) return 0;
  int an = 1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &an, sizeof(an));
  sockaddr_in a = sockAdresse(ip, port);
  int fehler = 0;
  socklen_t n = sizeof(fehler);
  if ((::connect(fd, (sockaddr*)&a, sizeof(a)) && errno != EINPROGRESS) || !warte(fd, POLLOUT, 5000)
      || getsockopt(fd, SOL_SOCKET, SO_ERROR, &fehler, &n) || fehler || !handschlag(host)) {
    stop();
    return 0;
  }
  return 1;
}

int WiFiClient::empfange(uint8_t* z, size_t n) {
  ssize_t k = recv(fd, z, n, 0);
  return k >= 0 ? k : errno == EAGAIN || errno == EINTR ? -1 : 0;
}
int WiFiClient::sende(const uint8_t* d, size_t n) {
  ssize_t k = send(fd, d, n, MSG_NOSIGNAL);
  return k >= 0 ? k : errno == EAGAIN || errno == EINTR ? -1 : 0;
}

void WiFiClient::fuelle() {
  if (fd < 0 || ende || gelesen < puffer.size()) return;
  puffer.resize(16384);
  gelesen = 0;
  int k = empfange(puffer.data(), puffer.size());
  puffer.resize(max(k, 0));
  if (k == 0) ende = true;
}

int WiFiClient::available() { fuelle(); return puffer.size() - gelesen; }
uint8_t WiFiClient::connected() { return available() > 0 || (fd >= 0 && !ende); }

int WiFiClient::read(uint8_t* z, size_t n) {
  size_t k = min(n, (size_t)available());
  if (!k) return -1;
  memcpy(z, &puffer[gelesen], k);
  gelesen += k;
  verbraucht += k;
  return k;
}

size_t WiFiClient::write(const uint8_t* d, size_t n) {
  size_t weg = 0;
  while (fd >= 0 && !ende && weg < n) {
    int k = sende(d + weg, n - weg);
    if (k > 0) weg += k;
    else if (k == 0) ende = true;
    else if (!warte(fd, POLLOUT, 5000)) break;
  }
  return weg;
}

void WiFiClient::stop() {
  if (fd >= 0) close(fd);
  fd = -1;
  ende = false;
  puffer.clear();
  gelesen = 0;
}

// ---------- TLS ----------

static SSL_CTX* tlsVorlage() {
  static SSL_CTX* c = [] {
    SSL_CTX* n = SSL_CTX_new(TLS_client_method());
    SSL_CTX_set_verify(n, SSL_VERIFY_NONE, nullptr);
    SSL_CTX_set_cipher_list(n, "DEFAULT@SECLEVEL=0");      // ältere Kameras haben kurze Schlüssel
    SSL_CTX_set_min_proto_version(n, TLS1_2_VERSION);
    SSL_CTX_set_mode(n, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    return n;
  }();
  return c;
}

bool WiFiClientSecure::handschlag(const char* host) {
  ssl = SSL_new(tlsVorlage());
  SSL_set_fd(ssl, fd);
  IPAddress ip;
  if (!ip.fromString(host)) SSL_set_tlsext_host_name(ssl, host);
  for (unsigned long start = millis(); millis() - start < 8000; ) {
    ERR_clear_error();
    int k = SSL_connect(ssl);
    if (k == 1) return true;
    int e = SSL_get_error(ssl, k);
    if (e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE) return false;
    warte(fd, e == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, 1000);
  }
  return false;
}

static int tlsErgebnis(SSL* ssl, int k) {
  if (k > 0) return k;
  int e = SSL_get_error(ssl, k);
  return e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE ? -1 : 0;
}
int WiFiClientSecure::empfange(uint8_t* z, size_t n) { ERR_clear_error(); return tlsErgebnis(ssl, SSL_read(ssl, z, n)); }
int WiFiClientSecure::sende(const uint8_t* d, size_t n) { ERR_clear_error(); return tlsErgebnis(ssl, SSL_write(ssl, d, n)); }

void WiFiClientSecure::stop() {
  if (ssl) { ERR_clear_error(); SSL_shutdown(ssl); SSL_free(ssl); }
  ssl = nullptr;
  WiFiClient::stop();
}

// ---------- UDP ----------

int WiFiUDP::begin(uint16_t port) {
  stop();
  fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  sockaddr_in a = sockAdresse(IPAddress(), port);
  return fd >= 0 && !bind(fd, (sockaddr*)&a, sizeof(a));
}
int WiFiUDP::endPacket() {
  sockaddr_in a = sockAdresse(this->ziel, zielPort);
  return sendto(fd, raus.data(), raus.size(), 0, (sockaddr*)&a, sizeof(a)) == (ssize_t)raus.size();
}
int WiFiUDP::parsePacket() {
  rein.resize(1500);
  ssize_t n = recv(fd, rein.data(), rein.size(), 0);
  rein.resize(max(n, (ssize_t)0));
  return rein.size();
}
int WiFiUDP::read(uint8_t* d, size_t n) {
  n = min(n, rein.size());
  memcpy(d, rein.data(), n);
  return n;
}
void WiFiUDP::stop() { if (fd >= 0) close(fd); fd = -1; }

// ---------- HTTP ----------

bool HTTPClient::begin(WiFiClient& c, const String& h, uint16_t p, const String& pf, bool) {
  client = &c;
  host = h; port = p; pfad = pf; kopf = "";
  groesse = -1;
  c.setTimeout(frist);
  return true;
}

// Bleibt die Verbindung offen, muss die Antwort ganz gelesen sein. Sonst ist Schließen billiger
void HTTPClient::end() {
  if (!client) return;
  if (!halten || stueckweise || groesse < 0 || client->verbraucht - anfang != (uint64_t)groesse) client->stop();
  client = nullptr;
}

int HTTPClient::frage(const char* art, const String* inhalt) {
  if (!client) return HTTPC_ERROR_CONNECTION_LOST;
  String text = String(art) + " " + pfad + (http10 ? " HTTP/1.0" : " HTTP/1.1") + "\r\nHost: " + host + ":" + String((int)port)
              + "\r\nUser-Agent: M5Stack\r\nConnection: " + (halten ? "keep-alive" : "close") + "\r\n" + kopf;
  if (inhalt) text += "Content-Length: " + String(inhalt->length()) + "\r\n";
  text += "\r\n";
  if (inhalt) text += *inhalt;
  for (int versuch = 0; ; versuch++) {
    bool alt = client->connected();
    if (!alt && !client->connect(host.c_str(), port)) return HTTPC_ERROR_CONNECTION_REFUSED;
    int code = client->print(text) == text.length() ? liesKopf() : HTTPC_ERROR_SEND_FAILED;
    if (code > 0) return code;
    client->stop();
    // Der Server darf eine offene Verbindung jederzeit schließen: Lesen dann einmal neu versuchen
    if (!alt || versuch || inhalt || code == HTTPC_ERROR_READ_TIMEOUT) return code;
  }
}

int HTTPClient::liesKopf() {
  groesse = -1;
  stueckweise = false;
  for (auto& g : gesammelt) g.second = "";
  int code = 0;
  std::string zeile;
  for (unsigned long seit = millis(); ; ) {
    int c = client->read();
    if (c < 0) {
      if (!client->connected()) return HTTPC_ERROR_CONNECTION_LOST;
      if (millis() - seit > frist) return HTTPC_ERROR_READ_TIMEOUT;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    seit = millis();
    if (c == '\r') continue;
    if (c != '\n') { if (zeile.size() < 8192) zeile += (char)c; continue; }
    if (zeile.empty()) {
      if (code == 100) { code = 0; continue; }
      anfang = client->verbraucht;
      return code ? code : HTTPC_ERROR_CONNECTION_LOST;
    }
    if (!code) {
      size_t p = zeile.find(' ');
      code = p == std::string::npos ? 0 : atoi(zeile.c_str() + p);
    } else if (size_t p = zeile.find(':'); p != std::string::npos) {
      std::string name = zeile.substr(0, p), wert = zeile.substr(min(zeile.size(), zeile.find_first_not_of(' ', p + 1)));
      if (!strcasecmp(name.c_str(), "Content-Length")) groesse = atoi(wert.c_str());
      if (!strcasecmp(name.c_str(), "Transfer-Encoding")) stueckweise = strcasestr(wert.c_str(), "chunked");
      for (auto& g : gesammelt) if (!strcasecmp(g.first.c_str(), name.c_str())) g.second = wert;
    }
    zeile.clear();
  }
}

String HTTPClient::header(const char* name) {
  for (auto& g : gesammelt) if (!strcasecmp(g.first.c_str(), name)) return g.second;
  return "";
}

String HTTPClient::getString() {
  String t;
  char teil[1024];
  auto lies = [&](size_t rest) {
    while (rest) {
      size_t k = client->readBytes(teil, min(rest, sizeof(teil)));
      if (!k) return false;
      t.concat(teil, k);
      rest -= k;
    }
    return true;
  };
  if (stueckweise) {
    for (;;) {
      size_t n = strtoul(client->readStringUntil('\n').c_str(), nullptr, 16);
      if (!n || !lies(n)) break;
      client->readStringUntil('\n');
    }
  } else if (groesse >= 0) {
    lies(groesse);
  } else {
    while (client->connected()) {
      int k = client->read((uint8_t*)teil, sizeof(teil));
      if (k > 0) t.concat(teil, k);
      else std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }
  return t;
}

String HTTPClient::errorToString(int code) {
  switch (code) {
    case HTTPC_ERROR_CONNECTION_REFUSED: return "connection refused";
    case HTTPC_ERROR_SEND_FAILED:        return "send failed";
    case HTTPC_ERROR_CONNECTION_LOST:    return "connection lost";
    case HTTPC_ERROR_READ_TIMEOUT:       return "read timeout";
    default:                             return "Fehler " + String(code);
  }
}
