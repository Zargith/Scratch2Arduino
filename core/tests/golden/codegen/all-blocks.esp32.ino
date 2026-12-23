// Emboîte: Tous les blocs
// ESP32 (DevKit)

#include <Adafruit_NeoPixel.h>
#include <DHT.h>
#include <ESP32Servo.h>
#include <LiquidCrystal.h>
#include <LiquidCrystal_I2C.h>
#include <U8x8lib.h>
#include <Wire.h>

Servo emb_servo_19;
LiquidCrystal_I2C* emb_lcd = nullptr;
DHT emb_dht_25(25, DHT11);
double emb_dht_25_last[2]; // last good temperature and humidity
U8X8_SSD1306_128X64_NONAME_HW_I2C emb_oled(U8X8_PIN_NONE);
LiquidCrystal emb_lcd16_16_17_18_19_2_23(16, 17, 18, 19, 2, 23);
Adafruit_NeoPixel emb_strip_23(8, 23, NEO_GRB + NEO_KHZ800);
byte emb_matrix_21_22_27[8]; // rows shown on the LED matrix

double var_score = 0; // score
double var_luminosite = 0; // luminosité

double emb_arg_duree_1 = 0; // input "durée" of flash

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

void emb_tone(int pin, double frequency) {
  if (frequency < 31) {
    noTone(pin);
  } else {
    tone(pin, (unsigned int)min(frequency, 65535.0));
  }
}

// HC-SR04: the echo lasts 58 microseconds per centimetre; 400 cm when nothing answers.
double emb_distance(int trig, int echo) {
  digitalWrite(trig, LOW);
  delayMicroseconds(2);
  digitalWrite(trig, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig, LOW);
  unsigned long duration = pulseIn(echo, HIGH, 25000UL);
  if (duration == 0) {
    return 400;
  }
  return min(duration / 58.0, 400.0);
}

void emb_motor(int en, int in1, int in2, int direction, double speed) {
  digitalWrite(in1, direction > 0 ? HIGH : LOW);
  digitalWrite(in2, direction < 0 ? HIGH : LOW);
  analogWrite(en, direction == 0 ? 0 : constrain((int)(speed * 2.55), 0, 255));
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

void emb_lcd16_line(LiquidCrystal& lcd, int row, const String& text) {
  lcd.setCursor(0, row - 1);
  for (unsigned int i = 0; i < 16; i++) {
    lcd.print(i < text.length() ? text[i] : ' ');
  }
}

void emb_oled_line(int row, const String& text) {
  char line[17];
  for (unsigned int i = 0; i < 16; i++) {
    line[i] = i < text.length() ? text[i] : ' ';
  }
  line[16] = '\0';
  emb_oled.drawString(0, row - 1, line);
}

void emb_pixel(Adafruit_NeoPixel& strip, double number, uint32_t colour) {
  if (number >= 1 && number <= strip.numPixels()) {
    strip.setPixelColor((int)number - 1, colour);
  }
}

// MAX7219 8x8 LED matrix: one byte per row, the left column is the high bit.
void emb_matrix_send(int din, int clk, int cs, byte reg, byte data) {
  digitalWrite(cs, LOW);
  shiftOut(din, clk, MSBFIRST, reg);
  shiftOut(din, clk, MSBFIRST, data);
  digitalWrite(cs, HIGH);
}

// Settings sent again with each picture: a voltage dip (buzzer, motor) can reset the chip.
void emb_matrix_settings(int din, int clk, int cs) {
  emb_matrix_send(din, clk, cs, 0x0F, 0);
  emb_matrix_send(din, clk, cs, 0x09, 0);
  emb_matrix_send(din, clk, cs, 0x0A, 4);
  emb_matrix_send(din, clk, cs, 0x0B, 7);
  emb_matrix_send(din, clk, cs, 0x0C, 1);
}

void emb_matrix_init(int din, int clk, int cs) {
  digitalWrite(cs, HIGH);
  emb_matrix_settings(din, clk, cs);
  for (byte row = 1; row <= 8; row++) {
    emb_matrix_send(din, clk, cs, row, 0);
  }
}

void emb_matrix_image(int din, int clk, int cs, byte* rows, const byte* image) {
  emb_matrix_settings(din, clk, cs);
  for (byte row = 0; row < 8; row++) {
    rows[row] = image[row];
    emb_matrix_send(din, clk, cs, row + 1, rows[row]);
  }
}

void emb_matrix_dot(int din, int clk, int cs, byte* rows, double x, double y, bool on) {
  const int column = (int)x;
  const int row = (int)y;
  if (column < 1 || column > 8 || row < 1 || row > 8) {
    return;
  }
  const byte bit = 0x80 >> (column - 1);
  rows[row - 1] = on ? (rows[row - 1] | bit) : (rows[row - 1] & ~bit);
  emb_matrix_send(din, clk, cs, row, rows[row - 1]);
}

long emb_random(double from, double to) {
  long low = (long)min(from, to);
  long high = (long)max(from, to);
  return random(low, high + 1);
}

double emb_map(double value, double fromLow, double fromHigh, double toLow, double toHigh) {
  if (fromHigh == fromLow) {
    return toLow;
  }
  return toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}

double emb_div(double a, double b) {
  return b == 0 ? 0 : a / b;
}

// Every script runs a little, then lets the others run (as in Scratch):
// a wait gives way to the other scripts instead of stopping the board.
struct EmbTask {
  unsigned int line;
  unsigned long wake;
};
#define EMB_START(t) if ((t)->line == 0xFFFF) return; switch ((t)->line) { case 0:
#define EMB_END(t) } (t)->line = 0xFFFF
#define EMB_YIELD(t) do { (t)->line = __LINE__; return; case __LINE__:; } while (0)
#define EMB_WAIT(t, seconds) do { (t)->wake = millis() + emb_ms(seconds); (t)->line = __LINE__; case __LINE__: if ((long)(millis() - (t)->wake) < 0) return; } while (0)
#define EMB_WAIT_UNTIL(t, condition) do { (t)->line = __LINE__; case __LINE__: if (!(condition)) return; } while (0)

unsigned long emb_ms(double seconds) {
  return seconds > 0 ? (unsigned long)(seconds * 1000.0) : 0;
}

long emb_i1;

EmbTask emb_task1;
void emb_script1() {
  EmbTask* const task = &emb_task1;
  EMB_START(task);
  var_score = 0;
  Serial.println(F("Bonjour \"Arduino\" !"));
  pinMode(4, INPUT_PULLUP);
  for (emb_i1 = 0; emb_i1 < (long)(3); ++emb_i1) {
    digitalWrite(16, HIGH);
    EMB_WAIT(task, 0.2);
    digitalWrite(16, LOW);
    var_score += 1;
    EMB_YIELD(task);
  }
  EMB_WAIT_UNTIL(task, (digitalRead(4) == LOW));
  for (;;) {
    var_luminosite = emb_map(analogRead(32), 0, 1023, 0, 255);
    emb_print(var_luminosite);
    analogWrite(18, constrain((int)(var_luminosite), 0, 255));
    if ((var_luminosite > 100) && ((var_score < 10) || (!(1 == 2)))) {
      digitalWrite(2, HIGH);
    } else {
      digitalWrite(2, LOW);
    }
    if (digitalRead(4) == HIGH) {
      EMB_WAIT(task, emb_div(emb_random(1, 10), ((double)((double)12 - 2) * ((double)0.5 + 0.5))));
    }
    EMB_YIELD(task);
  }
  EMB_END(task);
}

EmbTask emb_task2;
void emb_script2() {
  EmbTask* const task = &emb_task2;
  EMB_START(task);
  for (;;) {
    { // flash
      emb_arg_duree_1 = 0.1;
      digitalWrite(2, HIGH);
      EMB_WAIT(task, emb_arg_duree_1);
      digitalWrite(2, LOW);
    }
    EMB_WAIT(task, 1);
    EMB_YIELD(task);
  }
  EMB_END(task);
}

EmbTask emb_task3;
void emb_script3() {
  EmbTask* const task = &emb_task3;
  EMB_START(task);
  analogWrite(5, 255);
  analogWrite(14, 0);
  analogWrite(15, 255);
  analogWrite(5, constrain((int)(((double)(analogRead(32) * 100.0 / 1023.0) * 2.55)), 0, 255));
  analogWrite(14, constrain((int)(0), 0, 255));
  analogWrite(15, constrain((int)((analogRead(33) * 100.0 / 1023.0)), 0, 255));
  emb_servo_19.write(constrain((int)(90), 0, 180));
  emb_tone(17, 392);
  EMB_WAIT(task, 0.2);
  noTone(17);
  for (;;) {
    if (emb_distance(13, 26) < 20) {
      emb_tone(17, 880);
      emb_motor(19, 23, 25, 0, 0);
    } else {
      noTone(17);
      emb_motor(19, 23, 25, 1, (analogRead(32) * 100.0 / 1023.0));
    }
    if (digitalRead(27) == LOW) {
      emb_print(emb_distance(13, 26));
    }
    EMB_WAIT(task, 0.1);
    EMB_YIELD(task);
  }
  EMB_END(task);
}

EmbTask emb_task4;
void emb_script4() {
  EmbTask* const task = &emb_task4;
  EMB_START(task);
  emb_lcd_line(1, F("Temperature"));
  emb_lcd_line(2, emb_text(emb_dht_read(emb_dht_25, emb_dht_25_last, false)));
  emb_oled_line(8, emb_text(emb_dht_read(emb_dht_25, emb_dht_25_last, true)));
  emb_strip_23.fill(emb_strip_23.Color(0, 0, 255));
  emb_strip_23.show();
  emb_pixel(emb_strip_23, 3, emb_strip_23.Color(255, 255, 255));
  emb_strip_23.show();
  {
    static const byte image[8] = {0x3C, 0x42, 0xA5, 0x81, 0xA5, 0x99, 0x42, 0x3C};
    emb_matrix_image(21, 22, 27, emb_matrix_21_22_27, image);
  }
  emb_matrix_dot(21, 22, 27, emb_matrix_21_22_27, 4, 4, false);
  EMB_WAIT(task, 2);
  emb_lcd->clear();
  emb_lcd16_line(emb_lcd16_16_17_18_19_2_23, 2, F("Bonjour !"));
  emb_lcd16_16_17_18_19_2_23.clear();
  emb_oled.clear();
  EMB_END(task);
}

void setup() {
  Serial.begin(9600);
  pinMode(13, OUTPUT);
  pinMode(14, OUTPUT);
  pinMode(15, OUTPUT);
  pinMode(21, OUTPUT);
  pinMode(22, OUTPUT);
  pinMode(26, INPUT);
  pinMode(27, OUTPUT);
  pinMode(32, INPUT);
  pinMode(33, INPUT);
  pinMode(4, INPUT_PULLUP);
  pinMode(5, OUTPUT);
  emb_servo_19.attach(19);
  emb_lcd_begin();
  emb_dht_25.begin();
  emb_oled.begin();
  emb_oled.setFont(u8x8_font_chroma48medium8_r);
  emb_lcd16_16_17_18_19_2_23.begin(16, 2);
  emb_strip_23.begin();
  emb_strip_23.setBrightness(64); // full brightness dazzles and draws too much current
  emb_strip_23.show();
  emb_matrix_init(21, 22, 27);
  analogReadResolution(10); // 0-1023, as on the Arduino boards
  randomSeed(micros());
}

void loop() {
  emb_script1();
  emb_script2();
  emb_script3();
  emb_script4();
}
