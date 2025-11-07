// ---------- RX: E32-433T30D-V8 + Wemos D1 mini ----------
#define E32_TTL_1W
#define FREQUENCY_433
#include <Arduino.h>
#include "LoRa_E32.h"

LoRa_E32 e32(D7, D5, D6);

// Встроенный светодиод на Wemos D1 mini
const unsigned long LED_TIMEOUT_MS = 4000;  // через сколько гасить, если тишина
unsigned long lastReceiveMs = 0;

#pragma pack(push, 1)
struct Payload {
  float temperature;
  float humidity;
  float bottomTemp;
  bool sht_ok;
};
#pragma pack(pop)
static_assert(sizeof(Payload) == 13, "Payload must be 13 bytes");

void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(LED_BUILTIN, OUTPUT);

  digitalWrite(LED_BUILTIN, HIGH);

  e32.begin();

  lastReceiveMs = millis();
}

void loop() {
  if (e32.available() >= (int)sizeof(Payload)) {
    ResponseStructContainer rsc = e32.receiveMessage(sizeof(Payload));
    if (rsc.status.code == E32_SUCCESS) {
      Payload p = *(Payload*)rsc.data;
      Serial.print(F("RX got: "));
      Serial.print(p.temperature, 2);
      Serial.print(F(" *C, "));
      Serial.print(p.humidity, 1);
      Serial.print(F(" %, ok="));
      Serial.print(p.sht_ok ? "1" : "0");
      Serial.print(F(" | "));
      Serial.print(p.bottomTemp, 2);
      Serial.print(F(" *C, "));
      Serial.println();

      digitalWrite(LED_BUILTIN, LOW);
      lastReceiveMs = millis();
    } else {
      Serial.print(F("RX error: "));
      Serial.println(rsc.status.getResponseDescription());
    }
    rsc.close();  // обязательно освобождаем
  }

  if (millis() - lastReceiveMs > LED_TIMEOUT_MS) {
    digitalWrite(LED_BUILTIN, HIGH);
  }

  yield();
}
