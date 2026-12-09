// Scratch2Arduino: Lampe pilotée par téléphone
// ESP32 (DevKit)

#include <BluetoothSerial.h>
#include <DHT.h>
#include <esp_mac.h>

BluetoothSerial s2a_phone;
DHT s2a_dht_4(4, DHT11);
double s2a_dht_4_last[2]; // last good temperature and humidity

double var_lampe = 0; // lampe
double var_temperature = 0; // temperature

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

// A DHT sensor does not always answer: keep its last good value.
double s2a_dht_read(DHT& sensor, double* last, bool humidity) {
  const float value = humidity ? sensor.readHumidity() : sensor.readTemperature();
  if (!isnan(value)) {
    last[humidity ? 1 : 0] = value;
  }
  return last[humidity ? 1 : 0];
}

void setup() {
  pinMode(25, OUTPUT);
  s2a_phone_begin();
  s2a_dht_4.begin();
  analogReadResolution(10); // 0-1023, as on the Arduino boards
}

void loop() {
  if (s2a_phone_received(String("allume"))) {
    digitalWrite(25, HIGH);
    var_lampe = 1;
    s2a_phone.println(String("Lampe allumée"));
  }
  if (s2a_phone_received(String("eteins"))) {
    digitalWrite(25, LOW);
    var_lampe = 0;
    s2a_phone.println(String("Lampe éteinte"));
  }
  if (s2a_phone_received(String("temperature"))) {
    var_temperature = s2a_dht_read(s2a_dht_4, s2a_dht_4_last, false);
    s2a_phone.println(String("Température (°C) :"));
    s2a_phone.println(s2a_text(var_temperature));
  }
  s2a_wait(0.1);
}
