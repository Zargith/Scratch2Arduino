// Scratch2Arduino: Tous les blocs
// ESP32 (DevKit)

#include <BluetoothSerial.h>
#include <esp_mac.h>

BluetoothSerial s2a_phone;

void s2a_tm_bit(int pin, bool high) {
  if (high) {
    pinMode(pin, INPUT);
  } else {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  delayMicroseconds(5);
}

void s2a_tm_start(int clk, int dio) {
  s2a_tm_bit(clk, true);
  s2a_tm_bit(dio, true);
  s2a_tm_bit(dio, false);
}

void s2a_tm_stop(int clk, int dio) {
  s2a_tm_bit(clk, false);
  s2a_tm_bit(dio, false);
  s2a_tm_bit(clk, true);
  s2a_tm_bit(dio, true);
}

void s2a_tm_byte(int clk, int dio, byte value) {
  for (int i = 0; i < 8; i++) {
    s2a_tm_bit(clk, false);
    s2a_tm_bit(dio, value & 1);
    value >>= 1;
    s2a_tm_bit(clk, true);
  }
  s2a_tm_bit(clk, false); // the display acknowledges
  s2a_tm_bit(dio, true);
  s2a_tm_bit(clk, true);
  s2a_tm_bit(clk, false);
}

void s2a_tm_show(int clk, int dio, bool show, long value) {
  static const byte digits[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
  byte segments[4] = {0, 0, 0, 0};
  if (show && (value > 9999 || value < -999)) {
    for (int i = 0; i < 4; i++) {
      segments[i] = 0x40;
    }
  } else if (show) {
    const bool negative = value < 0;
    unsigned long rest = labs(value);
    int i = 3;
    do {
      segments[i--] = digits[rest % 10];
      rest /= 10;
    } while (rest > 0 && i >= 0);
    if (negative && i >= 0) {
      segments[i] = 0x40;
    }
  }
  s2a_tm_start(clk, dio);
  s2a_tm_byte(clk, dio, 0x40); // the digits follow one another
  s2a_tm_stop(clk, dio);
  s2a_tm_start(clk, dio);
  s2a_tm_byte(clk, dio, 0xC0); // from the first digit
  for (int i = 0; i < 4; i++) {
    s2a_tm_byte(clk, dio, segments[i]);
  }
  s2a_tm_stop(clk, dio);
  s2a_tm_start(clk, dio);
  s2a_tm_byte(clk, dio, show ? 0x8F : 0x80); // on at full brightness, or off
  s2a_tm_stop(clk, dio);
}

void s2a_stepper(int in1, int in2, int in3, int in4, double degrees, double rpm) {
  static const byte phases[4] = {0b1100, 0b0110, 0b0011, 0b1001};
  const int pins[4] = {in1, in2, in3, in4};
  const long steps = lround(degrees * 2048.0 / 360.0);
  const unsigned long pause = 60000000UL / ((unsigned long)constrain(round(rpm), 1.0, 15.0) * 2048UL);
  int phase = 0;
  for (long done = 0; done < labs(steps); done++) {
    phase = (phase + (steps > 0 ? 1 : 3)) % 4;
    for (int i = 0; i < 4; i++) {
      digitalWrite(pins[i], (phases[phase] >> (3 - i)) & 1 ? HIGH : LOW);
    }
    delay(pause / 1000);
    delayMicroseconds(pause % 1000);
  }
  for (int i = 0; i < 4; i++) {
    digitalWrite(pins[i], LOW); // coils off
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

// Phone over Bluetooth: named "S2A-xxxx" like the Live program, pairing without a code.
void s2a_phone_begin() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  char name[16];
  snprintf(name, sizeof(name), "S2A-%02X%02X", mac[4], mac[5]);
  s2a_phone.enableSSP(false, false);
  s2a_phone.begin(name);
}

// Messages of the phone (a Bluetooth terminal app).
String s2a_phone_line;   // last message, until a block recognises it
String s2a_phone_buffer; // message being received
double s2a_phone_value = 0;

// Lower case, accents and spaces around removed: " Éteins" is "eteins".
String s2a_simple(const String& text) {
  static const char* const kPlain = "aaaaaaaceeeeiiiidnooooo/ouuuuypy"; // U+00E0 to U+00FF
  String result;
  for (unsigned int i = 0; i < text.length(); i++) {
    unsigned char c = text[i];
    if (c == 0xC3 && i + 1 < text.length()) {
      unsigned char next = text[++i];
      if (next >= 0x80 && next <= 0x9F) {
        next += 0x20; // capital letter
      }
      result += next >= 0xA0 && next <= 0xBF ? kPlain[next - 0xA0] : '?';
    } else {
      result += (char)tolower(c);
    }
  }
  result.trim();
  return result;
}

void s2a_phone_poll() {
  while (s2a_phone.available() > 0) {
    const char c = s2a_phone.read();
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      if (s2a_phone_buffer.length() < 60) {
        s2a_phone_buffer += c;
      }
      continue;
    }
    s2a_phone_buffer.trim();
    if (s2a_phone_buffer.length() > 0) {
      s2a_phone_line = s2a_phone_buffer;
      char* end = nullptr;
      const double number = strtod(s2a_phone_line.c_str(), &end);
      if (end != s2a_phone_line.c_str() && *end == '\0') {
        s2a_phone_value = number;
      }
    }
    s2a_phone_buffer = "";
  }
}

bool s2a_phone_received(const String& message) {
  s2a_phone_poll();
  if (s2a_phone_line.length() == 0 || s2a_simple(s2a_phone_line) != s2a_simple(message)) {
    return false;
  }
  s2a_phone_line = ""; // true only once for each message
  return true;
}

double s2a_phone_number() {
  s2a_phone_poll();
  return s2a_phone_value;
}

void setup() {
  pinMode(16, INPUT_PULLUP);
  pinMode(17, OUTPUT);
  pinMode(18, OUTPUT);
  pinMode(23, OUTPUT);
  pinMode(25, OUTPUT);
  pinMode(32, INPUT);
  pinMode(33, INPUT);
  pinMode(4, INPUT_PULLUP);
  pinMode(5, INPUT);
  s2a_phone_begin();
  analogReadResolution(10); // 0-1023, as on the Arduino boards
  // Bluetooth module: TXD to pin 19, RXD to pin 2
  s2a_tm_show(13, 14, false, 0);
}

void loop() {
  if (s2a_phone_received(String("tourne"))) {
    s2a_stepper(17, 18, 23, 25, s2a_phone_number(), 12);
    s2a_phone.println(String("ok"));
  }
  if (analogRead(33) < 256) {
    s2a_tm_show(13, 14, true, lround((analogRead(32) * 100.0 / 1023.0)));
  }
  if (digitalRead(4) == LOW) {
    s2a_phone.println(String("bouton"));
  }
  if (digitalRead(5) == HIGH) {
    if (digitalRead(16) == LOW) {
      s2a_phone.println(String("alerte"));
    }
  }
}
