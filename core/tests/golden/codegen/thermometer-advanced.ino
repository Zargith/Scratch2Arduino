// Scratch2Arduino: Thermomètre
// Arduino Uno

#include <DHT.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>

#include "my_code.h" // My code

LiquidCrystal_I2C* s2a_lcd = nullptr;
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

// I2C LCD modules use the address 0x27 or 0x3F.
void s2a_lcd_begin() {
  Wire.begin();
  Wire.beginTransmission(0x27);
  const bool first = Wire.endTransmission() == 0;
  s2a_lcd = new LiquidCrystal_I2C(first ? 0x27 : 0x3F, 16, 2);
  s2a_lcd->init();
  s2a_lcd->backlight();
}

void s2a_lcd_line(int row, const String& text) {
  s2a_lcd->setCursor(0, row - 1);
  for (unsigned int i = 0; i < 16; i++) {
    s2a_lcd->print(i < text.length() ? text[i] : ' ');
  }
}

void setup() {
  s2a_lcd_begin();
  s2a_dht_3.begin();
}

void loop() {
  s2a_lcd_line(1, F("Temperature (F)"));
  s2a_lcd_line(2, s2a_text(fahrenheit(s2a_dht_read(s2a_dht_3, s2a_dht_3_last, false))));
  s2a_wait(2);
  if (confort(s2a_dht_read(s2a_dht_3, s2a_dht_3_last, false), s2a_dht_read(s2a_dht_3, s2a_dht_3_last, true)) == 1) {
    s2a_lcd_line(1, F("Air agreable"));
  } else {
    s2a_lcd_line(1, F("Air a surveiller"));
  }
  s2a_lcd_line(2, s2a_text(s2a_dht_read(s2a_dht_3, s2a_dht_3_last, true)));
  s2a_wait(2);
}
