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
