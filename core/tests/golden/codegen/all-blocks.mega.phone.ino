// Emboîte: Tous les blocs
// Arduino Mega 2560

#include <SoftwareSerial.h>

SoftwareSerial emb_phone(10, 11);

void emb_tm_bit(int pin, bool high) {
  if (high) {
    pinMode(pin, INPUT);
  } else {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  delayMicroseconds(5);
}

void emb_tm_start(int clk, int dio) {
  emb_tm_bit(clk, true);
  emb_tm_bit(dio, true);
  emb_tm_bit(dio, false);
}

void emb_tm_stop(int clk, int dio) {
  emb_tm_bit(clk, false);
  emb_tm_bit(dio, false);
  emb_tm_bit(clk, true);
  emb_tm_bit(dio, true);
}

void emb_tm_byte(int clk, int dio, byte value) {
  for (int i = 0; i < 8; i++) {
    emb_tm_bit(clk, false);
    emb_tm_bit(dio, value & 1);
    value >>= 1;
    emb_tm_bit(clk, true);
  }
  emb_tm_bit(clk, false); // the display acknowledges
  emb_tm_bit(dio, true);
  emb_tm_bit(clk, true);
  emb_tm_bit(clk, false);
}

void emb_tm_show(int clk, int dio, bool show, long value) {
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
  emb_tm_start(clk, dio);
  emb_tm_byte(clk, dio, 0x40); // the digits follow one another
  emb_tm_stop(clk, dio);
  emb_tm_start(clk, dio);
  emb_tm_byte(clk, dio, 0xC0); // from the first digit
  for (int i = 0; i < 4; i++) {
    emb_tm_byte(clk, dio, segments[i]);
  }
  emb_tm_stop(clk, dio);
  emb_tm_start(clk, dio);
  emb_tm_byte(clk, dio, show ? 0x8F : 0x80); // on at full brightness, or off
  emb_tm_stop(clk, dio);
}

void emb_stepper(int in1, int in2, int in3, int in4, double degrees, double rpm) {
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

String emb_text(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    return String((long)value);
  }
  return String(value, 2);
}

String emb_text(const String& value) {
  return value;
}

// Messages of the phone (a Bluetooth terminal app).
String emb_phone_line;   // last message, until a block recognises it
String emb_phone_buffer; // message being received
double emb_phone_value = 0;

// Lower case, accents and spaces around removed: " Éteins" is "eteins".
String emb_simple(const String& text) {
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

void emb_phone_poll() {
  while (emb_phone.available() > 0) {
    const char c = emb_phone.read();
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      if (emb_phone_buffer.length() < 60) {
        emb_phone_buffer += c;
      }
      continue;
    }
    emb_phone_buffer.trim();
    if (emb_phone_buffer.length() > 0) {
      emb_phone_line = emb_phone_buffer;
      char* end = nullptr;
      const double number = strtod(emb_phone_line.c_str(), &end);
      if (end != emb_phone_line.c_str() && *end == '\0') {
        emb_phone_value = number;
      }
    }
    emb_phone_buffer = "";
  }
}

bool emb_phone_received(const String& message) {
  emb_phone_poll();
  if (emb_phone_line.length() == 0 || emb_simple(emb_phone_line) != emb_simple(message)) {
    return false;
  }
  emb_phone_line = ""; // true only once for each message
  return true;
}

double emb_phone_number() {
  emb_phone_poll();
  return emb_phone_value;
}

void setup() {
  pinMode(12, OUTPUT);
  pinMode(13, OUTPUT);
  pinMode(2, INPUT_PULLUP);
  pinMode(3, INPUT);
  pinMode(7, INPUT_PULLUP);
  pinMode(8, OUTPUT);
  pinMode(9, OUTPUT);
  pinMode(A0, INPUT);
  pinMode(A1, INPUT);
  emb_phone.begin(9600);
  // Bluetooth module: TXD to pin 10, RXD to pin 11
  emb_tm_show(4, 5, false, 0);
}

void loop() {
  if (emb_phone_received(String("tourne"))) {
    emb_stepper(8, 9, 12, 13, emb_phone_number(), 12);
    emb_phone.println(String("ok"));
  }
  if (analogRead(A1) < 256) {
    emb_tm_show(4, 5, true, lround((analogRead(A0) * 100.0 / 1023.0)));
  }
  if (digitalRead(2) == LOW) {
    emb_phone.println(String("bouton"));
  }
  if (digitalRead(3) == HIGH) {
    if (digitalRead(7) == LOW) {
      emb_phone.println(String("alerte"));
    }
  }
}
