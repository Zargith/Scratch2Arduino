// Emboîte: Robot télécommandé
// ESP32 (DevKit)

#include <BluetoothSerial.h>
#include <esp_mac.h>

#include "my_code.h" // My code

BluetoothSerial emb_phone;

String emb_text(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    return String((long)value);
  }
  return String(value, 2);
}

String emb_text(const String& value) {
  return value;
}

// Phone over Bluetooth: named "Emboite-xxxx" like the Live program, pairing without a code.
void emb_phone_begin() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  char name[16];
  snprintf(name, sizeof(name), "Emboite-%02X%02X", mac[4], mac[5]);
  emb_phone.enableSSP(false, false);
  emb_phone.begin(name);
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
  emb_phone_begin();
  analogReadResolution(10); // 0-1023, as on the Arduino boards
  rouler(0, 0);
}

void loop() {
  if (emb_phone_received(String("avance"))) {
    rouler(80, 80);
    emb_phone.println(String("ok : avance"));
  }
  if (emb_phone_received(String("recule"))) {
    rouler(-80, -80);
    emb_phone.println(String("ok : recule"));
  }
  if (emb_phone_received(String("gauche"))) {
    rouler(-60, 60);
    emb_phone.println(String("ok : gauche"));
  }
  if (emb_phone_received(String("droite"))) {
    rouler(60, -60);
    emb_phone.println(String("ok : droite"));
  }
  if (emb_phone_received(String("stop"))) {
    rouler(0, 0);
    emb_phone.println(String("ok : stop"));
  }
}
