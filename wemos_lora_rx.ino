// ---------- RX: E32-433T30D-V8 + Wemos D1 mini ----------
#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <Hash.h>
#include <WebSocketsClient.h>
#include <time.h>

#include "LoRa_E32.h"
#include "config.h"
#include "protocol_v1.h"
#include "aead.h"
#include "config_ws.h"
#include "protocol_ws_v1.h"

// EEPROM layout
#define EE_SIZE 64
#define EE_MAGIC_ADDR 0
#define EE_SALT_ADDR 1  // 7 байт
#define EE_CNT_ADDR 8   // 4 байта BE
#define EE_MAGIC_VAL 0x42

#define WS_PLAIN_LEN (HEADER_LEN + sizeof(SpiderPayload))

static uint8_t SELF_ID = SELF_ID_DEFAULT;
static uint8_t DST_ID = DST_ID_DEFAULT;

LoRa_E32 e32(D7, D5, D6);
WebSocketsClient webSocket;

const unsigned long LED_TIMEOUT_MS = 4000;
unsigned long lastReceiveMs = 0;

uint8_t g_wsSalt7[7];

static uint8_t randByteFromNoise() {
  uint8_t r = 0;
  for (uint8_t i = 0; i < 8; i++) {
    r ^= (uint8_t)(analogRead(A0) & 0xFF);
    delay(1);
  }
  r ^= (uint8_t)micros();
  return r;
}

void eepromInitOrLoad() {
  EEPROM.begin(EE_SIZE);
  uint8_t magic = EEPROM.read(EE_MAGIC_ADDR);
  if (magic != EE_MAGIC_VAL) {
    for (uint8_t i = 0; i < 7; i++) {
      uint8_t rb = randByteFromNoise();
      g_wsSalt7[i] = rb ? rb : (i + 1);
      EEPROM.write(EE_SALT_ADDR + i, g_wsSalt7[i]);
    }

    EEPROM.write(EE_MAGIC_ADDR, EE_MAGIC_VAL);
    EEPROM.commit();
  } else {
    for (uint8_t i = 0; i < 7; i++) {
      g_wsSalt7[i] = EEPROM.read(EE_SALT_ADDR + i);
    }
  }
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setOutputPower(20.5);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  Serial.print(F("WiFi connecting"));

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(F("."));
  }

  Serial.print(F("\nWiFi connected, IP="));
  Serial.println(WiFi.localIP());
}

void setupTime() {
  //configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  configTime(0, 0, "ru.pool.ntp.org", "time.google.com");
  Serial.print(F("Waiting for time sync"));

  time_t now = time(nullptr);
  while (now < 1700000000) {  // ~2023-11-14
    delay(500);
    Serial.print(F("."));
    now = time(nullptr);
  }
  Serial.print(F("\nTime: "));
  Serial.println(ctime(&now));
}

void setupWebSocket() {
  webSocket.begin(WS_HOST, WS_PORT, WS_PATH);
  webSocket.onEvent(webSocketEvent);
  webSocket.setReconnectInterval(5000);
  webSocket.enableHeartbeat(15000, 3000, 2);  // ping каждые 15s, таймаут 3s, 2 потери = реконнект
}

void webSocketEvent(WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_DISCONNECTED:
      Serial.println(F("[WS] Disconnected"));
      break;
    case WStype_CONNECTED:
      Serial.println(F("[WS] Connected"));
      break;
    case WStype_TEXT:
      Serial.println(F("[WS] Text frame (ignored)"));
      break;
    case WStype_BIN:
      Serial.println(F("[WS] Binary frame (downlink not used)"));
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(A0, INPUT);

  eepromInitOrLoad();
  connectWiFi();
  delay(200);
  setupTime();
  setupWebSocket();

  pinMode(LED_BUILTIN, OUTPUT);

  digitalWrite(LED_BUILTIN, HIGH);

  e32.begin();

  lastReceiveMs = millis();
}

void loop() {
  webSocket.loop();

  bool catched = catchFrameFromLora();
  unsigned long now = millis();

  if (catched) {
    lastReceiveMs = now;
  } else {
    yield();
  }

  if (now - lastReceiveMs >= LED_TIMEOUT_MS) {
    digitalWrite(LED_BUILTIN, HIGH);
  } else {
    digitalWrite(LED_BUILTIN, LOW);
  }
}

bool catchFrameFromLora() {
  if (e32.available() <= 0) {
    return false;
  }

  ResponseStructContainer rsc = e32.receiveMessage(sizeof(Frame));
  if (rsc.status.code != E32_SUCCESS) {
    Serial.print(F("RX error: "));
    Serial.println(rsc.status.getResponseDescription());
    rsc.close();
    return true;
  }

  Frame* f = (Frame*)rsc.data;

  // Проверим MAGIC/VER:
  if (f->header[0] != MAGIC0 || f->header[1] != MAGIC1 || f->header[2] != VER) {
    Serial.println(F("BAD MAGIC/VER"));
    rsc.close();
    return true;
  }

  uint8_t srcId = f->header[3];
  uint8_t dstId = f->header[4];
  uint8_t type = f->header[5];
  uint32_t cnt = read_be32(&f->header[6]);
  uint8_t pl_len = f->header[10];

  if (pl_len != sizeof(SpiderPayload)) {
    Serial.println(F("PL_LEN mismatch"));
    rsc.close();
    return true;
  }

  // Проверяем тег и расшифровываем (в отдельный буфер)
  uint8_t ptBuf[sizeof(SpiderPayload)];
  memcpy(ptBuf, f->payload, sizeof(SpiderPayload));
  bool ok = aead_decrypt_and_verify(AEAD_KEY, f->nonce,
                                    f->header, sizeof(f->header),
                                    ptBuf, sizeof(ptBuf),
                                    f->tag);
  if (!ok) {
    Serial.println(F("BAD TAG (drop)"));
    rsc.close();
    return true;
  }

  SpiderPayload p;
  memcpy(&p, ptBuf, sizeof(SpiderPayload));

  // Доставляем приложению, если пакет мне или broadcast
  if (dstId == SELF_ID || dstId == BROADCAST_ID) {
    Serial.print(F("DELIVER: SRC="));
    Serial.print(srcId);
    Serial.print(F(" CNT="));
    Serial.print(cnt);
    Serial.print(F(" | T="));
    Serial.print(p.temperature, 2);
    Serial.print(F(" *C, H="));
    Serial.print(p.humidity, 1);
    Serial.print(F(" | T1="));
    Serial.print(p.temperatureExt, 2);
    Serial.println(F(" *C"));

    sendToServer(srcId, cnt, p);
  }

  rsc.close();
  return true;
}

void sendToServer(uint8_t srcId, uint32_t cnt32, const SpiderPayload& pl) {
  if (WiFi.status() != WL_CONNECTED) return;
  if (!webSocket.isConnected()) return;

  // 1. Собираем расширенный payload = SpiderPayload + ts
  SpiderWsPayload wpl;
  wpl.temperature = pl.temperature;
  wpl.humidity = pl.humidity;
  wpl.temperatureExt = pl.temperatureExt;
  wpl.ts = (uint32_t)time(nullptr);  // Unix time (сек)

  // 2. Собираем WS frame
  WsFrame f;

  // HEADER: srcId, dstId (условно сервер=0x01), type= SENSOR_SPIDER и PL_LEN=sizeof(SpiderWsPayload)
  ws_buildHeader(f.header, srcId, 0x01 /*dst*/, (uint8_t)SENSOR_SPIDER, cnt32, sizeof(SpiderWsPayload));

  // NONCE: srcId + cnt32 + wsSalt7
  ws_buildNonce12(f.nonce, srcId, cnt32, g_wsSalt7);

  // PAYLOAD (plaintext)
  memcpy(f.payload, &wpl, sizeof(SpiderWsPayload));

  // 3. Шифруем payload и считаем tag. HEADER идёт в AAD, как ты хотел.
  aead_encrypt(WS_AEAD_KEY,
               f.nonce,
               f.header, WS_HEADER_LEN,
               f.payload, sizeof(SpiderWsPayload),
               f.tag);

  // 4. Отправляем frame целиком бинарным сообщением
  webSocket.sendBIN((uint8_t*)&f, sizeof(WsFrame));
}
