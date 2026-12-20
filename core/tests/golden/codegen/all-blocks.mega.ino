// Scratch2Arduino: Tous les blocs
// Arduino Mega 2560

#include <Adafruit_NeoPixel.h>
#include <DHT.h>
#include <LiquidCrystal.h>
#include <LiquidCrystal_I2C.h>
#include <Servo.h>
#include <U8x8lib.h>
#include <Wire.h>

Servo s2a_servo_10;
LiquidCrystal_I2C* s2a_lcd = nullptr;
DHT s2a_dht_13(13, DHT11);
double s2a_dht_13_last[2]; // last good temperature and humidity
U8X8_SSD1306_128X64_NONAME_HW_I2C s2a_oled(U8X8_PIN_NONE);
LiquidCrystal s2a_lcd16_7_8_9_10_11_12(7, 8, 9, 10, 11, 12);
Adafruit_NeoPixel s2a_strip_12(8, 12, NEO_GRB + NEO_KHZ800);
byte s2a_matrix_A4_A5_A3[8]; // rows shown on the LED matrix

double var_score = 0; // score
double var_luminosite = 0; // luminosité

double s2a_arg_duree_1 = 0; // input "durée" of flash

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

void s2a_tone(int pin, double frequency) {
  if (frequency < 31) {
    noTone(pin);
  } else {
    tone(pin, (unsigned int)min(frequency, 65535.0));
  }
}

// HC-SR04: the echo lasts 58 microseconds per centimetre; 400 cm when nothing answers.
double s2a_distance(int trig, int echo) {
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

void s2a_motor(int en, int in1, int in2, int direction, double speed) {
  digitalWrite(in1, direction > 0 ? HIGH : LOW);
  digitalWrite(in2, direction < 0 ? HIGH : LOW);
  analogWrite(en, direction == 0 ? 0 : constrain((int)(speed * 2.55), 0, 255));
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

void s2a_lcd16_line(LiquidCrystal& lcd, int row, const String& text) {
  lcd.setCursor(0, row - 1);
  for (unsigned int i = 0; i < 16; i++) {
    lcd.print(i < text.length() ? text[i] : ' ');
  }
}

void s2a_oled_line(int row, const String& text) {
  char line[17];
  for (unsigned int i = 0; i < 16; i++) {
    line[i] = i < text.length() ? text[i] : ' ';
  }
  line[16] = '\0';
  s2a_oled.drawString(0, row - 1, line);
}

void s2a_pixel(Adafruit_NeoPixel& strip, double number, uint32_t colour) {
  if (number >= 1 && number <= strip.numPixels()) {
    strip.setPixelColor((int)number - 1, colour);
  }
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

double s2a_map(double value, double fromLow, double fromHigh, double toLow, double toHigh) {
  if (fromHigh == fromLow) {
    return toLow;
  }
  return toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}

double s2a_div(double a, double b) {
  return b == 0 ? 0 : a / b;
}

// Every script runs a little, then lets the others run (as in Scratch):
// a wait gives way to the other scripts instead of stopping the board.
struct S2ATask {
  unsigned int line;
  unsigned long wake;
};
#define S2A_START(t) if ((t)->line == 0xFFFF) return; switch ((t)->line) { case 0:
#define S2A_END(t) } (t)->line = 0xFFFF
#define S2A_YIELD(t) do { (t)->line = __LINE__; return; case __LINE__:; } while (0)
#define S2A_WAIT(t, seconds) do { (t)->wake = millis() + s2a_ms(seconds); (t)->line = __LINE__; case __LINE__: if ((long)(millis() - (t)->wake) < 0) return; } while (0)
#define S2A_WAIT_UNTIL(t, condition) do { (t)->line = __LINE__; case __LINE__: if (!(condition)) return; } while (0)

unsigned long s2a_ms(double seconds) {
  return seconds > 0 ? (unsigned long)(seconds * 1000.0) : 0;
}

long s2a_i1;

S2ATask s2a_task1;
void s2a_script1() {
  S2ATask* const task = &s2a_task1;
  S2A_START(task);
  var_score = 0;
  Serial.println(F("Bonjour \"Arduino\" !"));
  pinMode(2, INPUT_PULLUP);
  for (s2a_i1 = 0; s2a_i1 < (long)(3); ++s2a_i1) {
    digitalWrite(7, HIGH);
    S2A_WAIT(task, 0.2);
    digitalWrite(7, LOW);
    var_score += 1;
    S2A_YIELD(task);
  }
  S2A_WAIT_UNTIL(task, (digitalRead(2) == LOW));
  for (;;) {
    var_luminosite = s2a_map(analogRead(A0), 0, 1023, 0, 255);
    s2a_print(var_luminosite);
    analogWrite(9, constrain((int)(var_luminosite), 0, 255));
    if ((var_luminosite > 100) && ((var_score < 10) || (!(1 == 2)))) {
      digitalWrite(LED_BUILTIN, HIGH);
    } else {
      digitalWrite(LED_BUILTIN, LOW);
    }
    if (digitalRead(2) == HIGH) {
      S2A_WAIT(task, s2a_div(s2a_random(1, 10), ((double)((double)12 - 2) * ((double)0.5 + 0.5))));
    }
    S2A_YIELD(task);
  }
  S2A_END(task);
}

S2ATask s2a_task2;
void s2a_script2() {
  S2ATask* const task = &s2a_task2;
  S2A_START(task);
  for (;;) {
    { // flash
      s2a_arg_duree_1 = 0.1;
      digitalWrite(LED_BUILTIN, HIGH);
      S2A_WAIT(task, s2a_arg_duree_1);
      digitalWrite(LED_BUILTIN, LOW);
    }
    S2A_WAIT(task, 1);
    S2A_YIELD(task);
  }
  S2A_END(task);
}

S2ATask s2a_task3;
void s2a_script3() {
  S2ATask* const task = &s2a_task3;
  S2A_START(task);
  analogWrite(3, 255);
  analogWrite(5, 0);
  analogWrite(6, 255);
  analogWrite(3, constrain((int)(((double)(analogRead(A0) * 100.0 / 1023.0) * 2.55)), 0, 255));
  analogWrite(5, constrain((int)(0), 0, 255));
  analogWrite(6, constrain((int)((analogRead(A1) * 100.0 / 1023.0)), 0, 255));
  s2a_servo_10.write(constrain((int)(90), 0, 180));
  s2a_tone(8, 392);
  S2A_WAIT(task, 0.2);
  noTone(8);
  for (;;) {
    if (s2a_distance(4, A2) < 20) {
      s2a_tone(8, 880);
      s2a_motor(10, 12, 13, 0, 0);
    } else {
      noTone(8);
      s2a_motor(10, 12, 13, 1, (analogRead(A0) * 100.0 / 1023.0));
    }
    if (digitalRead(A3) == LOW) {
      s2a_print(s2a_distance(4, A2));
    }
    S2A_WAIT(task, 0.1);
    S2A_YIELD(task);
  }
  S2A_END(task);
}

S2ATask s2a_task4;
void s2a_script4() {
  S2ATask* const task = &s2a_task4;
  S2A_START(task);
  s2a_lcd_line(1, F("Temperature"));
  s2a_lcd_line(2, s2a_text(s2a_dht_read(s2a_dht_13, s2a_dht_13_last, false)));
  s2a_oled_line(8, s2a_text(s2a_dht_read(s2a_dht_13, s2a_dht_13_last, true)));
  s2a_strip_12.fill(s2a_strip_12.Color(0, 0, 255));
  s2a_strip_12.show();
  s2a_pixel(s2a_strip_12, 3, s2a_strip_12.Color(255, 255, 255));
  s2a_strip_12.show();
  {
    static const byte image[8] = {0x3C, 0x42, 0xA5, 0x81, 0xA5, 0x99, 0x42, 0x3C};
    s2a_matrix_image(A4, A5, A3, s2a_matrix_A4_A5_A3, image);
  }
  s2a_matrix_dot(A4, A5, A3, s2a_matrix_A4_A5_A3, 4, 4, false);
  S2A_WAIT(task, 2);
  s2a_lcd->clear();
  s2a_lcd16_line(s2a_lcd16_7_8_9_10_11_12, 2, F("Bonjour !"));
  s2a_lcd16_7_8_9_10_11_12.clear();
  s2a_oled.clear();
  S2A_END(task);
}

void setup() {
  Serial.begin(9600);
  pinMode(2, INPUT_PULLUP);
  pinMode(3, OUTPUT);
  pinMode(4, OUTPUT);
  pinMode(5, OUTPUT);
  pinMode(6, OUTPUT);
  pinMode(A0, INPUT);
  pinMode(A1, INPUT);
  pinMode(A2, INPUT);
  pinMode(A3, OUTPUT);
  pinMode(A4, OUTPUT);
  pinMode(A5, OUTPUT);
  pinMode(LED_BUILTIN, OUTPUT);
  s2a_servo_10.attach(10);
  s2a_lcd_begin();
  s2a_dht_13.begin();
  s2a_oled.begin();
  s2a_oled.setFont(u8x8_font_chroma48medium8_r);
  s2a_lcd16_7_8_9_10_11_12.begin(16, 2);
  s2a_strip_12.begin();
  s2a_strip_12.setBrightness(64); // full brightness dazzles and draws too much current
  s2a_strip_12.show();
  s2a_matrix_init(A4, A5, A3);
  randomSeed(micros());
}

void loop() {
  s2a_script1();
  s2a_script2();
  s2a_script3();
  s2a_script4();
}
