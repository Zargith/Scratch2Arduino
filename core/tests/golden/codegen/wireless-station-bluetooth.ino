// Emboîte: Station météo Bluetooth
// ESP32 (DevKit)

#include <DHT.h>

DHT emb_dht_4(4, DHT11);
double emb_dht_4_last[2]; // last good temperature and humidity

double var_temperature = 0; // temperature
double var_humidite = 0; // humidite

void emb_print(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    Serial.println((long)value);
  } else {
    Serial.println(value, 2);
  }
}

void emb_print(const String& value) {
  Serial.println(value);
}

void emb_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

// A DHT sensor does not always answer: keep its last good value.
double emb_dht_read(DHT& sensor, double* last, bool humidity) {
  const float value = humidity ? sensor.readHumidity() : sensor.readTemperature();
  if (!isnan(value)) {
    last[humidity ? 1 : 0] = value;
  }
  return last[humidity ? 1 : 0];
}

void setup() {
  Serial.begin(9600);
  pinMode(2, OUTPUT);
  pinMode(25, OUTPUT);
  emb_dht_4.begin();
  analogReadResolution(10); // 0-1023, as on the Arduino boards
}

void loop() {
  var_temperature = emb_dht_read(emb_dht_4, emb_dht_4_last, false);
  var_humidite = emb_dht_read(emb_dht_4, emb_dht_4_last, true);
  emb_print(var_temperature);
  if (var_temperature > 25) {
    digitalWrite(25, HIGH);
  } else {
    digitalWrite(25, LOW);
  }
  digitalWrite(2, HIGH);
  emb_wait(0.2);
  digitalWrite(2, LOW);
  emb_wait(2);
}
