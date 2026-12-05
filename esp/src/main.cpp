// Cau noi STM32 <-> server SmartHome (Giai doan 2: telemetry + su kien + thi hanh & ACK lenh).
//
// Nhan tu STM32 (Serial 115200):  ENV:  STATE:  EVT:  RES:
// Gui xuong STM32:                ACK:<so>   NET:<0|1>   CMD:<id>,...
//                                 (dong bat dau bang # la log, STM32 bo qua)
// Giao tiep server:               POST /api/iot/telemetry
//                                 GET  /api/iot/commands
//                                 POST /api/iot/commands/ack

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include "secrets.h"

static const uint32_t POLL_MS        = 1200;    // hoi lenh tu app
static const uint32_t NET_MS         = 5000;    // bao trang thai mang cho STM32
static const uint32_t ONLINE_MS      = 12000;   // qua han nay khong goi duoc server thi coi la mat mang
static const uint32_t RETRY_MS       = 3000;    // gui lai su kien
static const uint32_t CMD_RETRY_MS   = 1200;    // gui lai CMD xuong STM32 neu chua thay RES
static const uint32_t CMD_TIMEOUT_MS = 2800;    // qua han cho RES tu STM32
static const uint32_t ACK_RETRY_MS   = 1500;    // thu lai ACK neu server loi mang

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
  int  light1, light2, lockOpen, alarm;
} st;

struct Evt { unsigned seq; char line[40]; };
static Evt evts[8];
static int nEvt = 0;
static uint32_t tEvtTry = 0;

struct PendingCmd {
  char     id[28];
  char     uart[84];
  char     status[12];
  uint32_t sentAt;
  bool     resent;
  bool     done;
};
static PendingCmd cmds[8];
static int nCmd = 0;
static uint32_t tAckTry = 0;

static char recentAck[8][28];
static int  recentAckIdx = 0;

static uint32_t tOk = 0;          // lan cuoi server tra loi 2xx
static bool everOk = false;

static bool online() {
  return WiFi.status() == WL_CONNECTED && everOk && millis() - tOk < ONLINE_MS;
}

static bool wasRecentlyAcked(const char *id) {
  for (int i = 0; i < 8; i++) {
    if (recentAck[i][0] && strcmp(recentAck[i], id) == 0) return true;
  }
  return false;
}

static void rememberAcked(const char *id) {
  strncpy(recentAck[recentAckIdx], id, sizeof(recentAck[0]) - 1);
  recentAck[recentAckIdx][sizeof(recentAck[0]) - 1] = 0;
  recentAckIdx = (recentAckIdx + 1) % 8;
}

static int findPendingCmd(const char *id) {
  for (int i = 0; i < nCmd; i++) {
    if (strcmp(cmds[i].id, id) == 0) return i;
  }
  return -1;
}

static void removePendingCmd(int idx) {
  if (idx < 0 || idx >= nCmd) return;
  if (idx < nCmd - 1) {
    memmove(&cmds[idx], &cmds[idx + 1], sizeof(PendingCmd) * (nCmd - 1 - idx));
  }
  nCmd--;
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
    if (!st.known || a != st.light1 || b != st.light2 || c != st.lockOpen || d != st.alarm) {
      st.changed = true;
    }
    st.known = true;
    st.light1 = a; st.light2 = b; st.lockOpen = c; st.alarm = d;
  } else if (!strncmp(s, "EVT:", 4)) {
    unsigned seq = strtoul(s + 4, nullptr, 10);
    for (int i = 0; i < nEvt; i++)
      if (evts[i].seq == seq) return;              // STM32 gui lai, da co trong hang
    if (nEvt == 8 || strlen(s) >= sizeof evts[0].line) return;
    evts[nEvt].seq = seq;
    strcpy(evts[nEvt].line, s);
    nEvt++;
  } else if (!strncmp(s, "RES:", 4)) {
    char *comma = strchr(s + 4, ',');
    if (!comma) return;
    *comma = 0;
    const char *id = s + 4;
    const char *status = comma + 1;
    Serial.printf("# STM32 RES %s -> %s\n", id, status);
    int idx = findPendingCmd(id);
    if (idx >= 0) {
      cmds[idx].done = true;
      strncpy(cmds[idx].status, status, sizeof(cmds[idx].status) - 1);
      cmds[idx].status[sizeof(cmds[idx].status) - 1] = 0;
    }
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
  char j[72];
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

// ---- Tach truong JSON don gian khong can thu vien ngoai ----
static bool jsonExtractString(const String &obj, const char *key, char *out, size_t outSize) {
  String pat = String("\"") + key + "\"";
  int p = obj.indexOf(pat);
  if (p < 0) return false;
  p = obj.indexOf(':', p + pat.length());
  if (p < 0) return false;
  p++;
  while (p < (int)obj.length() && (obj[p] == ' ' || obj[p] == '\t')) p++;
  if (p >= (int)obj.length() || obj[p] != '"') return false;
  p++;
  size_t w = 0;
  while (p < (int)obj.length()) {
    char c = obj[p++];
    if (c == '\\' && p < (int)obj.length()) {
      c = obj[p++];
    } else if (c == '"') {
      out[w] = 0;
      return true;
    }
    if (w + 1 < outSize) out[w++] = c;
  }
  return false;
}

static bool jsonExtractInt(const String &obj, const char *key, int &out) {
  String pat = String("\"") + key + "\"";
  int p = obj.indexOf(pat);
  if (p < 0) return false;
  p = obj.indexOf(':', p + pat.length());
  if (p < 0) return false;
  p++;
  while (p < (int)obj.length() && (obj[p] == ' ' || obj[p] == '\t')) p++;
  if (p >= (int)obj.length()) return false;
  out = atoi(obj.c_str() + p);
  return true;
}

static bool jsonExtractBool(const String &obj, const char *key, bool &out) {
  String pat = String("\"") + key + "\"";
  int p = obj.indexOf(pat);
  if (p < 0) return false;
  p = obj.indexOf(':', p + pat.length());
  if (p < 0) return false;
  p++;
  while (p < (int)obj.length() && (obj[p] == ' ' || obj[p] == '\t')) p++;
  if (obj.startsWith("true", p)) { out = true; return true; }
  if (obj.startsWith("false", p)) { out = false; return true; }
  return false;
}

static void enqueueAndSendCmd(const char *id, const char *uartLine) {
  if (!id[0] || !uartLine[0]) return;
  if (strlen(id) >= sizeof(cmds[0].id) || strlen(uartLine) >= sizeof(cmds[0].uart)) return;
  if (findPendingCmd(id) >= 0 || wasRecentlyAcked(id)) return;
  if (nCmd >= 8) return;

  PendingCmd &c = cmds[nCmd++];
  memset(&c, 0, sizeof(c));
  strcpy(c.id, id);
  strcpy(c.uart, uartLine);
  c.sentAt = millis();
  c.resent = false;
  c.done = false;

  Serial.printf("%s\n", c.uart);
  Serial.printf("# gui STM32: %s\n", c.uart);
}

static void pollCommands() {
  String body;
  if (request("GET", "/api/iot/commands", nullptr, &body) != 200) return;
  if (body.indexOf("\"commands\":[]") >= 0) return;

  int arrStart = body.indexOf("\"commands\":");
  if (arrStart < 0) return;
  arrStart = body.indexOf('[', arrStart);
  if (arrStart < 0) return;

  int i = arrStart + 1;
  int len = body.length();
  while (i < len) {
    char c = body[i];
    if (c == ']') break;
    if (c == '{') {
      int objStart = i;
      int depth = 0;
      bool inStr = false;
      while (i < len) {
        char ch = body[i];
        if (inStr) {
          if (ch == '\\' && i + 1 < len) { i += 2; continue; }
          if (ch == '"') inStr = false;
        } else {
          if (ch == '"') inStr = true;
          else if (ch == '{') depth++;
          else if (ch == '}') {
            depth--;
            if (depth == 0) {
              String obj = body.substring(objStart, i + 1);
              char id[28] = {0};
              char uart[84] = {0};
              if (jsonExtractString(obj, "id", id, sizeof(id))) {
                if (!jsonExtractString(obj, "uartLine", uart, sizeof(uart))) {
                  char ctype[16] = {0};
                  int chNum = 0;
                  bool isOn = false;
                  if (jsonExtractString(obj, "type", ctype, sizeof(ctype)) &&
                      strcmp(ctype, "DEVICE") == 0 &&
                      jsonExtractInt(obj, "relayChannel", chNum) &&
                      (chNum == 1 || chNum == 2) &&
                      jsonExtractBool(obj, "isOn", isOn)) {
                    snprintf(uart, sizeof(uart), "CMD:%s,LIGHT,%d,%d", id, chNum, isOn ? 1 : 0);
                  }
                }
                if (uart[0]) enqueueAndSendCmd(id, uart);
              }
              break;
            }
          }
        }
        i++;
      }
    }
    i++;
  }
}

static void checkPendingCommands() {
  uint32_t now = millis();
  bool anyDone = false;

  for (int i = 0; i < nCmd; i++) {
    if (cmds[i].done) {
      anyDone = true;
      continue;
    }
    uint32_t elapsed = now - cmds[i].sentAt;
    if (!cmds[i].resent && elapsed >= CMD_RETRY_MS) {
      cmds[i].resent = true;
      Serial.printf("%s\n", cmds[i].uart);
    } else if (elapsed >= CMD_TIMEOUT_MS) {
      cmds[i].done = true;
      strcpy(cmds[i].status, "TIMEOUT");
      anyDone = true;
      Serial.printf("# CMD timeout: %s\n", cmds[i].id);
    }
  }

  if (!anyDone || (tAckTry && now - tAckTry < ACK_RETRY_MS)) return;

  String idsJson = "[";
  String resJson = "[";
  int doneIdx[8];
  int doneCount = 0;

  for (int i = 0; i < nCmd; i++) {
    if (!cmds[i].done) continue;
    if (doneCount > 0) {
      idsJson += ",";
      resJson += ",";
    }
    idsJson += "\"" + String(cmds[i].id) + "\"";
    resJson += "{\"id\":\"" + String(cmds[i].id) + "\",\"status\":\"" + String(cmds[i].status) + "\"}";
    doneIdx[doneCount++] = i;
  }
  idsJson += "]";
  resJson += "]";

  if (!doneCount) return;

  String payload = "{\"commandIds\":" + idsJson + ",\"results\":" + resJson + "}";
  tAckTry = now;
  int code = request("POST", "/api/iot/commands/ack", payload.c_str(), nullptr);
  if ((code >= 200 && code < 300) || code == 400 || code == 422) {
    for (int k = doneCount - 1; k >= 0; k--) {
      rememberAcked(cmds[doneIdx[k]].id);
      removePendingCmd(doneIdx[k]);
    }
    tAckTry = 0;
  }
}

void setup() {
  Serial.setRxBufferSize(1024);
  Serial.begin(115200);
  Serial.println();
  Serial.println("# ESP khoi dong (Stage 2)");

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
    checkPendingCommands();
    if (millis() - tPoll >= POLL_MS) {
      tPoll = millis();
      pollCommands();
      readStm();
      checkPendingCommands();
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
