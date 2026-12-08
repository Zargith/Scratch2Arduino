// Scratch2Arduino: Thermomètre
// Arduino Uno

#include <DHT.h>
#include <LiquidCrystal.h>

LiquidCrystal s2a_lcd16_12_11_10_9_8_7(12, 11, 10, 9, 8, 7);
DHT s2a_dht_3(3, DHT11);
double s2a_dht_3_last[2]; // last good temperature and humidity

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

String s2a_text(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    return String((long)value);
  }
  return String(value, 2);
}

String s2a_text(const String& value) {
  return value;
}

// A DHT sensor does not always answer: keep its last good value.
double s2a_dht_read(DHT& sensor, double* last, bool humidity) {
  const float value = humidity ? sensor.readHumidity() : sensor.readTemperature();
  if (!isnan(value)) {
    last[humidity ? 1 : 0] = value;
  }
  return last[humidity ? 1 : 0];
}

void s2a_lcd16_line(LiquidCrystal& lcd, int row, const String& text) {
  lcd.setCursor(0, row - 1);
  for (unsigned int i = 0; i < 16; i++) {
    lcd.print(i < text.length() ? text[i] : ' ');
  }
}

void setup() {
  s2a_lcd16_12_11_10_9_8_7.begin(16, 2);
  s2a_dht_3.begin();
}

void loop() {
  s2a_lcd16_line(s2a_lcd16_12_11_10_9_8_7, 1, F("Temperature (C)"));
  s2a_lcd16_line(s2a_lcd16_12_11_10_9_8_7, 2, s2a_text(s2a_dht_read(s2a_dht_3, s2a_dht_3_last, false)));
  s2a_wait(2);
  s2a_lcd16_line(s2a_lcd16_12_11_10_9_8_7, 1, F("Humidite (%)"));
  s2a_lcd16_line(s2a_lcd16_12_11_10_9_8_7, 2, s2a_text(s2a_dht_read(s2a_dht_3, s2a_dht_3_last, true)));
  s2a_wait(2);
}
