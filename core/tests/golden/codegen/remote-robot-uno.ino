// Emboîte: Robot télécommandé (Uno + HC-05)
// Arduino Uno

#include <SoftwareSerial.h>

SoftwareSerial emb_phone(10, 11);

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

// Functions ("define" blocks), run by the "call" blocks.
void emb_function_avancer();
void emb_function_reculer();
void emb_function_tourner_a_gauche();
void emb_function_tourner_a_droite();
void emb_function_arreter();

void emb_function_avancer() {
  emb_motor(9, 8, 7, 1, 80);
  emb_motor(3, 5, 4, 1, 80);
}

void emb_function_reculer() {
  emb_motor(9, 8, 7, -1, 80);
  emb_motor(3, 5, 4, -1, 80);
}

void emb_function_tourner_a_gauche() {
  emb_motor(9, 8, 7, -1, 60);
  emb_motor(3, 5, 4, 1, 60);
}

void emb_function_tourner_a_droite() {
  emb_motor(9, 8, 7, 1, 60);
  emb_motor(3, 5, 4, -1, 60);
}

void emb_function_arreter() {
  emb_motor(9, 8, 7, 0, 0);
  emb_motor(3, 5, 4, 0, 0);
}

void setup() {
  pinMode(3, OUTPUT);
  pinMode(4, OUTPUT);
  pinMode(5, OUTPUT);
  pinMode(7, OUTPUT);
  pinMode(8, OUTPUT);
  pinMode(9, OUTPUT);
  emb_phone.begin(9600);
  // Bluetooth module: TXD to pin 10, RXD to pin 11
  emb_function_arreter();
}

void loop() {
  if (emb_phone_received(String("avance"))) {
    emb_function_avancer();
    emb_phone.println(String("ok : avance"));
  }
  if (emb_phone_received(String("recule"))) {
    emb_function_reculer();
    emb_phone.println(String("ok : recule"));
  }
  if (emb_phone_received(String("gauche"))) {
    emb_function_tourner_a_gauche();
    emb_phone.println(String("ok : gauche"));
  }
  if (emb_phone_received(String("droite"))) {
    emb_function_tourner_a_droite();
    emb_phone.println(String("ok : droite"));
  }
  if (emb_phone_received(String("stop"))) {
    emb_function_arreter();
    emb_phone.println(String("ok : stop"));
  }
}
