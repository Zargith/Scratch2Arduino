// Scratch2Arduino: Jeu de réaction
// Arduino Uno

#include <U8x8lib.h>

#include "my_code.h" // My code

U8X8_SSD1306_128X64_NONAME_HW_I2C s2a_oled(U8X8_PIN_NONE);
byte s2a_matrix_12_11_10[8]; // rows shown on the LED matrix

double var_score = 0; // score

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void s2a_tone(int pin, double frequency) {
  if (frequency < 31) {
    noTone(pin);
  } else {
    tone(pin, (unsigned int)min(frequency, 65535.0));
  }
}

// A silent buzzer is let go: otherwise the flicker of LEDs on the same GND hums through it.
void s2a_quiet(int pin) {
  noTone(pin);
  pinMode(pin, INPUT);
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

void s2a_oled_line(int row, const String& text) {
  char line[17];
  for (unsigned int i = 0; i < 16; i++) {
    line[i] = i < text.length() ? text[i] : ' ';
  }
  line[16] = '\0';
  s2a_oled.drawString(0, row - 1, line);
}

// MAX7219 8x8 LED matrix: one byte per row, the left column is the high bit.
void s2a_matrix_send(int din, int clk, int cs, byte reg, byte data) {
  digitalWrite(cs, LOW);
  shiftOut(din, clk, MSBFIRST, reg);
  shiftOut(din, clk, MSBFIRST, data);
  digitalWrite(cs, HIGH);
}

// Settings sent again with each picture: a voltage dip (buzzer, motor) can reset the chip.
void s2a_matrix_settings(int din, int clk, int cs) {
  s2a_matrix_send(din, clk, cs, 0x0F, 0);
  s2a_matrix_send(din, clk, cs, 0x09, 0);
  s2a_matrix_send(din, clk, cs, 0x0A, 4);
  s2a_matrix_send(din, clk, cs, 0x0B, 7);
  s2a_matrix_send(din, clk, cs, 0x0C, 1);
}

void s2a_matrix_init(int din, int clk, int cs) {
  digitalWrite(cs, HIGH);
  s2a_matrix_settings(din, clk, cs);
  for (byte row = 1; row <= 8; row++) {
    s2a_matrix_send(din, clk, cs, row, 0);
  }
}

void s2a_matrix_image(int din, int clk, int cs, byte* rows, const byte* image) {
  s2a_matrix_settings(din, clk, cs);
  for (byte row = 0; row < 8; row++) {
    rows[row] = image[row];
    s2a_matrix_send(din, clk, cs, row + 1, rows[row]);
  }
}

void s2a_matrix_dot(int din, int clk, int cs, byte* rows, double x, double y, bool on) {
  const int column = (int)x;
  const int row = (int)y;
  if (column < 1 || column > 8 || row < 1 || row > 8) {
    return;
  }
  const byte bit = 0x80 >> (column - 1);
  rows[row - 1] = on ? (rows[row - 1] | bit) : (rows[row - 1] & ~bit);
  s2a_matrix_send(din, clk, cs, row, rows[row - 1]);
}

long s2a_random(double from, double to) {
  long low = (long)min(from, to);
  long high = (long)max(from, to);
  return random(low, high + 1);
}

void setup() {
  pinMode(10, OUTPUT);
  pinMode(11, OUTPUT);
  pinMode(12, OUTPUT);
  pinMode(2, INPUT_PULLUP);
  s2a_oled.begin();
  s2a_oled.setFont(u8x8_font_chroma48medium8_r);
  s2a_matrix_init(12, 11, 10);
  randomSeed(micros());
  var_score = 0;
  s2a_oled_line(1, F("Jeu de reaction"));
  s2a_oled_line(3, s2a_text(var_score));
  s2a_oled_line(4, F("Record"));
  s2a_oled_line(5, s2a_text(record()));
}

void loop() {
  while (!(!(digitalRead(2) == LOW))) {
    delay(1);
  }
  {
    static const byte image[8] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    s2a_matrix_image(12, 11, 10, s2a_matrix_12_11_10, image);
  }
  s2a_wait(s2a_random(1, 4));
  if (digitalRead(2) == LOW) {
    {
      static const byte image[8] = {0x3C, 0x42, 0xA5, 0x81, 0x99, 0xA5, 0x42, 0x3C};
      s2a_matrix_image(12, 11, 10, s2a_matrix_12_11_10, image);
    }
    s2a_tone(8, 150);
    s2a_wait(0.5);
    s2a_quiet(8);
  } else {
    {
      static const byte image[8] = {0x00, 0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18};
      s2a_matrix_image(12, 11, 10, s2a_matrix_12_11_10, image);
    }
    s2a_tone(8, 523);
    s2a_wait(0.1);
    s2a_quiet(8);
    while (!(digitalRead(2) == LOW)) {
      delay(1);
    }
    {
      static const byte image[8] = {0x00, 0x01, 0x03, 0x06, 0x8C, 0xD8, 0x70, 0x20};
      s2a_matrix_image(12, 11, 10, s2a_matrix_12_11_10, image);
    }
    var_score += 1;
    nouveauRecord(var_score);
    s2a_oled_line(5, s2a_text(record()));
    s2a_oled_line(3, s2a_text(var_score));
  }
  s2a_wait(1);
}
