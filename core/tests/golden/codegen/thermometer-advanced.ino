// Emboîte: Thermomètre
// Arduino Uno

#include <DHT.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>

#include "my_code.h" // My code

LiquidCrystal_I2C* emb_lcd = nullptr;
DHT emb_dht_3(3, DHT11);
double emb_dht_3_last[2]; // last good temperature and humidity

void emb_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

String emb_text(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    return String((long)value);
  }
  return String(value, 2);
}

String emb_text(const String& value) {
  return value;
}

// A DHT sensor does not always answer: keep its last good value.
double emb_dht_read(DHT& sensor, double* last, bool humidity) {
  const float value = humidity ? sensor.readHumidity() : sensor.readTemperature();
  if (!isnan(value)) {
    last[humidity ? 1 : 0] = value;
  }
  return last[humidity ? 1 : 0];
}

// I2C LCD modules use the address 0x27 or 0x3F.
void emb_lcd_begin() {
  Wire.begin();
  Wire.beginTransmission(0x27);
  const bool first = Wire.endTransmission() == 0;
  emb_lcd = new LiquidCrystal_I2C(first ? 0x27 : 0x3F, 16, 2);
  emb_lcd->init();
  emb_lcd->backlight();
}

void emb_lcd_line(int row, const String& text) {
  emb_lcd->setCursor(0, row - 1);
  for (unsigned int i = 0; i < 16; i++) {
    emb_lcd->print(i < text.length() ? text[i] : ' ');
  }
}

void setup() {
  emb_lcd_begin();
  emb_dht_3.begin();
}

void loop() {
  emb_lcd_line(1, F("Temperature (F)"));
  emb_lcd_line(2, emb_text(fahrenheit(emb_dht_read(emb_dht_3, emb_dht_3_last, false))));
  emb_wait(2);
  if (confort(emb_dht_read(emb_dht_3, emb_dht_3_last, false), emb_dht_read(emb_dht_3, emb_dht_3_last, true)) == 1) {
    emb_lcd_line(1, F("Air agreable"));
  } else {
    emb_lcd_line(1, F("Air a surveiller"));
  }
  emb_lcd_line(2, emb_text(emb_dht_read(emb_dht_3, emb_dht_3_last, true)));
  emb_wait(2);
}
