// Cau noi STM32 <-> server SmartHome (Giai doan 2: telemetry + su kien + thi hanh & ACK lenh).
//
// Nhan tu STM32 (Serial 115200):  ENV:  STATE:  EVT:  RES:  PIN:
// Gui xuong STM32:                ACK:<so>   NET:<0|1>   CMD:<id>,...   PINRES:<so>,OK|ERR|OFF
//                                 (dong bat dau bang # la log, STM32 bo qua)
// Giao tiep server:               POST /api/iot/telemetry
//                                 GET  /api/iot/commands
//                                 POST /api/iot/commands/ack
//                                 POST /api/auth/login, /api/lock/change-pin  (ma doi tren kit)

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
static const uint32_t STALE_MS       = 10000;   // mat lien lac lau hon the nay: lenh dang cho la lenh cu
static const uint32_t PIN_GIVEUP_MS  = 60000;   // thoi doi ma tren app (STM32 cho toi da 90 s)
#define ID_SIZE 44                              // id lenh dai toi da 40 ky tu (UUID la 36)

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
  char     id[ID_SIZE];
  char     uart[96];
  char     status[12];
  uint32_t sentAt;
  bool     resent;
  bool     done;
};
static PendingCmd cmds[8];
static int nCmd = 0;
static uint32_t tAckTry = 0;

static char recentAck[8][ID_SIZE];
static int  recentAckIdx = 0;

// DOOR-11: bo cac lenh nam san tren server luc vua ket noi (lai)
static uint32_t tPollOk = 0;
static bool polled = false;
static bool flushing = false;

// ma vua doi tren kit, can bao len tai khoan app
static struct {
  bool     pending, hasLast;
  unsigned seq, lastSeq;
  uint32_t t0;
  char     oldPin[8], newPin[8], lastNew[8];
  char     lastStatus[4];
} pin;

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

static bool isPin(const char *s) {
  size_t n = strlen(s);
  return n >= 4 && n <= 6 && strspn(s, "0123456789") == n;
}

static void finishPin(unsigned seq, const char *newPin, const char *status) {
  if (!seq) return;                       // ma doi tu app (healPin): STM32 khong cho tra loi
  pin.hasLast = true;
  pin.lastSeq = seq;
  strcpy(pin.lastNew, newPin);
  strcpy(pin.lastStatus, status);
  Serial.printf("PINRES:%u,%s\n", seq, status);
}

// PIN:<so>,<ma cu>,<ma moi>   (STM32 gui lai toi khi co PINRES)
static void onPinLine(char *p) {
  unsigned seq = strtoul(p, &p, 10);
  if (*p != ',') return;
  char *o = p + 1;
  char *n = strchr(o, ',');
  if (!n) return;
  *n++ = 0;
  if (!isPin(o) || !isPin(n)) return;

  if (pin.hasLast && seq == pin.lastSeq && !strcmp(n, pin.lastNew)) {
    Serial.printf("PINRES:%u,%s\n", seq, pin.lastStatus);
    return;
  }
  if (pin.pending && seq == pin.seq && !strcmp(n, pin.newPin)) return;
  pin.pending = true;
  pin.seq = seq;
  pin.t0 = millis();
  strcpy(pin.oldPin, o);
  strcpy(pin.newPin, n);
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
  } else if (!strncmp(s, "PIN:", 4)) {
    onPinLine(s + 4);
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
static int request(const char *method, const char *path, const char *body, String *resp,
                   const char *bearer = nullptr) {
  int code = -1;
  for (int attempt = 0; attempt < 2; attempt++) {  // ket noi cu co the da bi server dong
    if (!http.begin(tls, String(API_BASE) + path)) return -1;
    http.setTimeout(8000);
    http.setUserAgent("ESP8266HTTPClient");        // server nhan ra kit qua ten nay khi doi ma
    if (bearer) http.addHeader("Authorization", String("Bearer ") + bearer);
    else http.addHeader("x-device-token", DEVICE_TOKEN);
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
  if (env.hasGas) {
    // Server bao dong ngay khi thay muc >= 200, con STM32 doi giu 5-10 s roi moi bao dong.
    // Chi gui >= 200 khi STM32 da bao dong, de app khong bao dong gia roi ket luon o do.
    bool gasAlarm = st.alarm == 2 || st.alarm == 3;
    int gas = (!gasAlarm && env.gas > 199) ? 199 : env.gas;
    int smoke = (st.alarm != 3 && env.smoke > 199) ? 199 : env.smoke;
    n += snprintf(j + n, sizeof j - n, ",\"gasLevel\":%d,\"smokeLevel\":%d", gas, smoke);
  }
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

// stale = lenh nam san tu truoc khi ket noi: khong gui xuong STM32, chi bao server la qua han.
// Tra ve true neu day la lenh chua tung thay.
static bool enqueueAndSendCmd(const char *id, const char *uartLine, bool stale) {
  if (!id[0] || !uartLine[0]) return false;
  if (strlen(id) >= sizeof(cmds[0].id) || strlen(uartLine) >= sizeof(cmds[0].uart)) return false;
  if (findPendingCmd(id) >= 0 || wasRecentlyAcked(id)) return false;
  if (nCmd >= 8) return true;

  PendingCmd &c = cmds[nCmd++];
  memset(&c, 0, sizeof(c));
  strcpy(c.id, id);
  strcpy(c.uart, uartLine);
  c.sentAt = millis();
  c.resent = false;
  c.done = false;

  if (stale) {
    c.done = true;
    strcpy(c.status, "TIMEOUT");
    Serial.printf("# bo lenh cu %s (nam cho tu truoc khi ket noi)\n", c.id);
  } else {
    Serial.printf("%s\n", c.uart);
    Serial.printf("# gui STM32: %s\n", c.uart);
  }
  return true;
}

// lenh server gui khong kem uartLine va khong phai bat/tat den: in mot lan de con biet
static void logUnknownCmd(const char *id, const char *type) {
  static char seen[4][ID_SIZE];
  static int next = 0;
  for (int i = 0; i < 4; i++)
    if (!strcmp(seen[i], id)) return;
  strncpy(seen[next], id, ID_SIZE - 1);
  next = (next + 1) % 4;
  Serial.printf("# khong hieu lenh %s (type=%s, khong co uartLine)\n", id, type);
}

static void pollCommands() {
  String body;
  if (request("GET", "/api/iot/commands", nullptr, &body) != 200) return;

  if (!polled || millis() - tPollOk > STALE_MS) flushing = true;
  polled = true;
  tPollOk = millis();
  if (body.indexOf("\"commands\":[]") >= 0) {
    flushing = false;
    return;
  }
  bool sawNew = false;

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
              char id[ID_SIZE] = {0};
              char uart[96] = {0};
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
                if (uart[0]) {
                  if (enqueueAndSendCmd(id, uart, flushing)) sawNew = true;
                } else {
                  char ctype[16] = {0};
                  jsonExtractString(obj, "type", ctype, sizeof(ctype));
                  logUnknownCmd(id, ctype);
                }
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
  if (!sawNew) flushing = false;
}

// Server chi cho ACK 6 s. Toi tre thi app bao "that bai" va giu ma cu, trong khi STM32 da doi:
// luc do bao lai ma moi len tai khoan app (nhu doi ma tren kit).
static void healPin(const PendingCmd &c) {
  const char *p = strstr(c.uart, ",SETPIN,");
  if (!p || strcmp(c.status, "OK") || pin.pending) return;
  char buf[20];
  strncpy(buf, p + 8, sizeof buf - 1);
  buf[sizeof buf - 1] = 0;
  char *n = strchr(buf, ',');
  if (!n) return;
  *n++ = 0;
  if (!isPin(buf) || !isPin(n)) return;
  pin.pending = true;
  pin.seq = 0;
  pin.t0 = millis();
  strcpy(pin.oldPin, buf);
  strcpy(pin.newPin, n);
  Serial.println("# server da het cho truoc khi nhan ACK: bao lai ma moi len app");
}

// cho STM32 tra RES de ACK ngay, khong de ban tin so do chen vao giua
static void waitStmResult(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    readStm();
    int waiting = 0;
    for (int i = 0; i < nCmd; i++) waiting += !cmds[i].done;
    if (!waiting) break;
    delay(2);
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
    if (elapsed >= CMD_TIMEOUT_MS) {        // xet truoc: lenh qua han thi khong gui lai
      cmds[i].done = true;
      strcpy(cmds[i].status, "TIMEOUT");
      anyDone = true;
      Serial.printf("# CMD timeout: %s\n", cmds[i].id);
    } else if (!cmds[i].resent && elapsed >= CMD_RETRY_MS) {
      cmds[i].resent = true;
      Serial.printf("%s\n", cmds[i].uart);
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
  String resp;
  int code = request("POST", "/api/iot/commands/ack", payload.c_str(), &resp);
  if ((code >= 200 && code < 300) || code == 400 || code == 422) {
    int got = doneCount;                   // so lenh server con giu trong hang luc nhan ACK
    if (code < 300) jsonExtractInt(resp, "acknowledged", got);
    if (got < doneCount)
      for (int k = 0; k < doneCount; k++) healPin(cmds[doneIdx[k]]);
    for (int k = doneCount - 1; k >= 0; k--) {
      rememberAcked(cmds[doneIdx[k]].id);
      removePendingCmd(doneIdx[k]);
    }
    tAckTry = 0;
  }
}

// ---- ma doi tren kit -> tai khoan app ----
#if defined(APP_USER) && defined(APP_PASS)
static String jsonEscape(const char *s) {
  String out;
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') out += '\\';
    out += *s;
  }
  return out;
}

static bool pushPinToApp(const char *oldPin, const char *newPin) {
  static char token[600];
  String body = String("{\"email\":\"") + jsonEscape(APP_USER) +
                "\",\"password\":\"" + jsonEscape(APP_PASS) + "\"}";
  String resp;
  if (request("POST", "/api/auth/login", body.c_str(), &resp) != 200) {
    Serial.println("# dang nhap app that bai: xem APP_USER / APP_PASS");
    return false;
  }
  token[0] = 0;
  if (!jsonExtractString(resp, "access_token", token, sizeof token) &&
      !jsonExtractString(resp, "token", token, sizeof token) &&
      !jsonExtractString(resp, "accessToken", token, sizeof token)) {
    Serial.println("# dang nhap xong nhung khong thay token trong phan hoi");
    return false;
  }

  // lan 1: ma hien tai cua app = ma cu cua kit. lan 2: app da co san ma moi
  const char *current[2] = {oldPin, newPin};
  for (int i = 0; i < 2; i++) {
    char j[64];
    snprintf(j, sizeof j, "{\"currentPin\":\"%s\",\"newPin\":\"%s\"}", current[i], newPin);
    int code = request("POST", "/api/lock/change-pin", j, &resp, token);
    bool ok = true;
    if (code >= 200 && code < 300 && !(jsonExtractBool(resp, "success", ok) && !ok)) {
      Serial.println("# app da nhan ma moi");
      return true;
    }
    Serial.printf("# change-pin tra %d: %s\n", code, resp.substring(0, 120).c_str());
    if (code < 200 || code >= 500) return false;   // loi mang / loi server
  }
  return false;
}
#endif

static void syncPin() {
  unsigned seq = pin.seq;                      // sao ra: STM32 co the gui ma khac trong luc cho server
  char oldPin[8], newPin[8];
  strcpy(oldPin, pin.oldPin);
  strcpy(newPin, pin.newPin);

  const char *status;
  if (millis() - pin.t0 >= PIN_GIVEUP_MS) {
    status = "ERR";
  } else {
#if defined(APP_USER) && defined(APP_PASS)
    if (WiFi.status() != WL_CONNECTED) return; // doi co mang
    status = pushPinToApp(oldPin, newPin) ? "OK" : "ERR";
#else
    Serial.println("# chua co APP_USER / APP_PASS trong secrets.h: khong doi duoc ma tren app");
    status = "OFF";
#endif
  }
  if (pin.seq == seq) pin.pending = false;
  finishPin(seq, newPin, status);
}

void setup() {
  Serial.setRxBufferSize(1024);
  Serial.begin(115200);
  Serial.println();
  Serial.println("# ESP khoi dong (Stage 2)");
#if defined(APP_USER) && defined(APP_PASS)
  Serial.println("# dong bo ma kit -> app: BAT");
#else
  Serial.println("# CHUA co APP_USER / APP_PASS trong secrets.h: doi ma tren kit se KHONG len app");
#endif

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
  if (pin.pending) syncPin();

  if (WiFi.status() == WL_CONNECTED) {
    if (nEvt && (!tEvtTry || millis() - tEvtTry >= RETRY_MS)) postEvent();
    checkPendingCommands();
    if (millis() - tPoll >= POLL_MS) {
      tPoll = millis();
      pollCommands();
      waitStmResult(500);
      checkPendingCommands();
    }
    if (env.fresh || st.changed) postTelemetry();
  } else {
    polled = false;                            // noi lai thi bo lenh dang cho
    if (millis() - tWifi >= 5000) {
      tWifi = millis();
      Serial.printf("# dang noi Wi-Fi \"%s\" (trang thai %d)\n", WIFI_SSID, (int)WiFi.status());
    }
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
