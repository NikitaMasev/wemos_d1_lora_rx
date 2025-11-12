// ---------- RX: E32-433T30D-V8 + Wemos D1 mini ----------
#include <Arduino.h>
#include "LoRa_E32.h"

#include "config.h"
#include "protocol_v1.h"
#include "aead.h"

static uint8_t SELF_ID = SELF_ID_DEFAULT;
static uint8_t DST_ID = DST_ID_DEFAULT;

LoRa_E32 e32(D7, D5, D6);

const unsigned long LED_TIMEOUT_MS = 4000;
unsigned long lastReceiveMs = 0;

void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(LED_BUILTIN, OUTPUT);

  digitalWrite(LED_BUILTIN, HIGH);

  e32.begin();

  lastReceiveMs = millis();
}

void loop() {
  bool catched = catchFrameFromLora();
  unsigned long now = millis();

  if (catched) {
    lastReceiveMs = now;
  } else {
    delay(5);
    ///TODO wifi interaction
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
  }

  rsc.close();
  return true;
}
