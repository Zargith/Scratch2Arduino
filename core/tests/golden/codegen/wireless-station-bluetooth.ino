// Scratch2Arduino: Station météo Bluetooth
// ESP32 (DevKit)

#include <DHT.h>

DHT s2a_dht_4(4, DHT11);
double s2a_dht_4_last[2]; // last good temperature and humidity

double var_temperature = 0; // temperature
double var_humidite = 0; // humidite

void s2a_print(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    Serial.println((long)value);
  } else {
    Serial.println(value, 2);
  }
}

void s2a_print(const String& value) {
  Serial.println(value);
}

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

// A DHT sensor does not always answer: keep its last good value.
double s2a_dht_read(DHT& sensor, double* last, bool humidity) {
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
  s2a_dht_4.begin();
  analogReadResolution(10); // 0-1023, as on the Arduino boards
}

void loop() {
  var_temperature = s2a_dht_read(s2a_dht_4, s2a_dht_4_last, false);
  var_humidite = s2a_dht_read(s2a_dht_4, s2a_dht_4_last, true);
  s2a_print(var_temperature);
  if (var_temperature > 25) {
    digitalWrite(25, HIGH);
  } else {
    digitalWrite(25, LOW);
  }
  digitalWrite(2, HIGH);
  s2a_wait(0.2);
  digitalWrite(2, LOW);
  s2a_wait(2);
}
