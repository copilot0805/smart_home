// Cau noi STM32 <-> server SmartHome. ESP chi chuyen tin, khong tu quyet dinh gi.
//
// Nhan tu STM32 (Serial 115200):  ENV:  STATE:  EVT:  RES:
// Gui xuong STM32:                ACK:<so>   NET:<0|1>   (dong bat dau bang # la log, STM32 bo qua)
// Gui len server:                 POST /api/iot/telemetry,  GET /api/iot/commands
//
// Giai doan 1: day so do len va IN lenh app gui xuong de biet dinh dang. Chua thi hanh lenh.

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include "secrets.h"

static const uint32_t POLL_MS     = 1500;    // hoi lenh
static const uint32_t NET_MS      = 5000;    // bao trang thai mang cho STM32
static const uint32_t ONLINE_MS   = 12000;   // qua han nay khong goi duoc server thi coi la mat mang
static const uint32_t RETRY_MS    = 3000;    // gui lai su kien

static BearSSL::WiFiClientSecure tls;
static BearSSL::Session session;
static HTTPClient http;

// ---- so lieu moi nhat tu STM32 ----
static struct {
  bool fresh, hasTH, hasGas;
  int  t10, h10, gas, smoke, warm;
  int  noTH;                      // so ban tin lien tiep khong co nhiet do
} env;

static struct {
  bool known, changed;
  int  light1, light2, lockOpen;
} st;

struct Evt { unsigned seq; char line[32]; };
static Evt evts[8];
static int nEvt = 0;
static uint32_t tEvtTry = 0;

static uint32_t tOk = 0;          // lan cuoi server tra loi 2xx
static bool everOk = false;
static String lastCommands;

static bool online() {
  return WiFi.status() == WL_CONNECTED && everOk && millis() - tOk < ONLINE_MS;
}

// ---- doc dong tu STM32 ----
static void onLine(char *s) {
  if (!strncmp(s, "ENV:", 4)) {
    // ENV:<t x10>,<h x10>,<gas>,<khoi>,<warm>  (truong co the trong)
    char *f[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    char *p = s + 4;
    for (int i = 0; i < 5 && p; i++) {
      f[i] = p;
      p = strchr(p, ',');
      if (p) *p++ = 0;
    }
    if (!f[4]) return;
    env.hasTH = f[0][0] && f[1][0];
    if (env.hasTH) { env.t10 = atoi(f[0]); env.h10 = atoi(f[1]); env.noTH = 0; }
    else if (env.noTH < 100) env.noTH++;
    env.hasGas = f[2][0] && f[3][0];
    if (env.hasGas) { env.gas = atoi(f[2]); env.smoke = atoi(f[3]); }
    env.warm = atoi(f[4]);
    env.fresh = true;
  } else if (!strncmp(s, "STATE:", 6)) {
    int a, b, c, d;
    if (sscanf(s + 6, "%d,%d,%d,%d", &a, &b, &c, &d) != 4) return;
    if (!st.known || a != st.light1 || b != st.light2 || c != st.lockOpen) st.changed = true;
    st.known = true;
    st.light1 = a; st.light2 = b; st.lockOpen = c;
  } else if (!strncmp(s, "EVT:", 4)) {
    unsigned seq = strtoul(s + 4, nullptr, 10);
    for (int i = 0; i < nEvt; i++)
      if (evts[i].seq == seq) return;              // STM32 gui lai, da co trong hang
    if (nEvt == 8 || strlen(s) >= sizeof evts[0].line) return;
    evts[nEvt].seq = seq;
    strcpy(evts[nEvt].line, s);
    nEvt++;
  } else if (!strncmp(s, "RES:", 4)) {
    Serial.printf("# STM32 tra loi %s\n", s);
  }
}

static void readStm() {
  static char buf[96];
  static size_t len = 0;
  static bool bad = false;

  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') {
      buf[len] = 0;
      if (!bad && len) onLine(buf);
      len = 0;
      bad = false;
    } else if (c == '\r') {
      continue;
    } else if (c < 0x20 || c > 0x7E || len >= sizeof buf - 1) {
      bad = true;
    } else {
      buf[len++] = c;
    }
  }
}

// ---- HTTPS, giu ket noi de khoi bat tay TLS moi lan ----
static int request(const char *method, const char *path, const char *body, String *resp) {
  int code = -1;
  for (int attempt = 0; attempt < 2; attempt++) {  // ket noi cu co the da bi server dong
    if (!http.begin(tls, String(API_BASE) + path)) return -1;
    http.setTimeout(8000);
    http.addHeader("x-device-token", DEVICE_TOKEN);
    if (body) http.addHeader("Content-Type", "application/json");
    code = body ? http.sendRequest(method, (const uint8_t *)body, strlen(body))
                : http.sendRequest(method);
    if (code > 0) {
      if (resp) *resp = http.getString();
      else http.getString();                       // doc het de dung lai ket noi
    }
    http.end();
    if (code > 0) break;
    tls.stop();
    readStm();
  }

  if (code >= 200 && code < 300) {
    tOk = millis();
    everOk = true;
  } else {
    Serial.printf("# %s %s loi %d %s\n", method, path, code,
                  code < 0 ? HTTPClient::errorToString(code).c_str() : "");
  }
  readStm();                                       // khong de day bo dem Serial
  return code;
}

static void postTelemetry() {
  char j[320];
  int n = snprintf(j, sizeof j, "{\"deviceIp\":\"%s\"", WiFi.localIP().toString().c_str());

  if (env.hasTH)
    n += snprintf(j + n, sizeof j - n, ",\"temperature\":%s,\"humidity\":%s,\"sensorFault\":false",
                  String(env.t10 / 10.0f, 1).c_str(), String(env.h10 / 10.0f, 1).c_str());
  else if (env.noTH >= 3)
    n += snprintf(j + n, sizeof j - n, ",\"sensorFault\":true,\"sensorFaultDetail\":\"SHTC3 khong doc duoc\"");
  if (env.hasGas)
    n += snprintf(j + n, sizeof j - n, ",\"gasLevel\":%d,\"smokeLevel\":%d", env.gas, env.smoke);
  n += snprintf(j + n, sizeof j - n, ",\"warmupRemainingSec\":%d", env.warm);
  if (st.known)
    n += snprintf(j + n, sizeof j - n, ",\"light1\":%s,\"light2\":%s,\"doorLocked\":%s",
                  st.light1 ? "true" : "false", st.light2 ? "true" : "false",
                  st.lockOpen ? "false" : "true");
  snprintf(j + n, sizeof j - n, "}");

  env.fresh = false;
  st.changed = false;
  request("POST", "/api/iot/telemetry", j, nullptr);
}

static void postEvent() {
  char j[64];
  snprintf(j, sizeof j, "{\"uartLine\":\"%s\"}", evts[0].line);
  tEvtTry = millis();
  int code = request("POST", "/api/iot/telemetry", j, nullptr);

  // 2xx: da nhan. 4xx: gui lai cung vo ich. Ca hai deu bao STM32 thoi gui
  if ((code >= 200 && code < 300) || code == 400 || code == 422) {
    Serial.printf("ACK:%u\n", evts[0].seq);
    memmove(&evts[0], &evts[1], sizeof(Evt) * (nEvt - 1));
    nEvt--;
    tEvtTry = 0;
  }
}

static void pollCommands() {
  String body;
  if (request("GET", "/api/iot/commands", nullptr, &body) != 200) return;
  if (body.indexOf("\"commands\":[]") >= 0) {
    lastCommands = "";
    return;
  }
  int at = body.indexOf("\"commands\":");
  if (at < 0) return;
  String cmds = body.substring(at);
  int ts = cmds.indexOf(",\"timestamp\"");         // bo gio cua server de khong in lap
  if (ts >= 0) cmds.remove(ts);
  if (cmds == lastCommands) return;
  lastCommands = cmds;
  cmds.replace('\r', ' ');
  cmds.replace('\n', ' ');
  Serial.printf("# LENH TU APP (chua thi hanh): %s\n", cmds.c_str());
}

void setup() {
  Serial.setRxBufferSize(1024);
  Serial.begin(115200);
  Serial.println();
  Serial.println("# ESP khoi dong");

  tls.setInsecure();             // demo mon hoc: khong kiem tra chung chi cua server
  tls.setSession(&session);
  http.setReuse(true);

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
}

void loop() {
  static uint32_t tPoll = 0, tNet = 0, tWifi = 0;
  static bool wasOnline = false;

  readStm();

  if (WiFi.status() == WL_CONNECTED) {
    if (nEvt && (!tEvtTry || millis() - tEvtTry >= RETRY_MS)) postEvent();
    if (millis() - tPoll >= POLL_MS) {
      tPoll = millis();
      pollCommands();
    }
    if (env.fresh || st.changed) postTelemetry();
  } else if (millis() - tWifi >= 5000) {
    tWifi = millis();
    Serial.printf("# dang noi Wi-Fi \"%s\" (trang thai %d)\n", WIFI_SSID, (int)WiFi.status());
  }

  bool now = online();
  if (now != wasOnline || millis() - tNet >= NET_MS) {
    if (now && !wasOnline) Serial.printf("# da noi server, IP %s\n", WiFi.localIP().toString().c_str());
    wasOnline = now;
    tNet = millis();
    Serial.printf("NET:%d\n", now ? 1 : 0);
  }
  delay(5);
}
