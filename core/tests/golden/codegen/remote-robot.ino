// Scratch2Arduino: Robot télécommandé
// ESP32 (DevKit)

#include <BluetoothSerial.h>
#include <esp_mac.h>

BluetoothSerial s2a_phone;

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

// Functions ("define" blocks), run by the "call" blocks.
void s2a_function_avancer();
void s2a_function_reculer();
void s2a_function_tourner_a_gauche();
void s2a_function_tourner_a_droite();
void s2a_function_arreter();

void s2a_function_avancer() {
  s2a_motor(25, 26, 27, 1, 80);
  s2a_motor(33, 18, 19, 1, 80);
}

void s2a_function_reculer() {
  s2a_motor(25, 26, 27, -1, 80);
  s2a_motor(33, 18, 19, -1, 80);
}

void s2a_function_tourner_a_gauche() {
  s2a_motor(25, 26, 27, -1, 60);
  s2a_motor(33, 18, 19, 1, 60);
}

void s2a_function_tourner_a_droite() {
  s2a_motor(25, 26, 27, 1, 60);
  s2a_motor(33, 18, 19, -1, 60);
}

void s2a_function_arreter() {
  s2a_motor(25, 26, 27, 0, 0);
  s2a_motor(33, 18, 19, 0, 0);
}

void setup() {
  pinMode(18, OUTPUT);
  pinMode(19, OUTPUT);
  pinMode(25, OUTPUT);
  pinMode(26, OUTPUT);
  pinMode(27, OUTPUT);
  pinMode(33, OUTPUT);
  s2a_phone_begin();
  analogReadResolution(10); // 0-1023, as on the Arduino boards
  s2a_function_arreter();
}

void loop() {
  if (s2a_phone_received(String("avance"))) {
    s2a_function_avancer();
    s2a_phone.println(String("ok : avance"));
  }
  if (s2a_phone_received(String("recule"))) {
    s2a_function_reculer();
    s2a_phone.println(String("ok : recule"));
  }
  if (s2a_phone_received(String("gauche"))) {
    s2a_function_tourner_a_gauche();
    s2a_phone.println(String("ok : gauche"));
  }
  if (s2a_phone_received(String("droite"))) {
    s2a_function_tourner_a_droite();
    s2a_phone.println(String("ok : droite"));
  }
  if (s2a_phone_received(String("stop"))) {
    s2a_function_arreter();
    s2a_phone.println(String("ok : stop"));
  }
}
