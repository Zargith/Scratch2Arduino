// Emboîte: Compte à rebours
// Arduino Uno

double var_secondes = 0; // secondes

void emb_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void emb_tone(int pin, double frequency) {
  if (frequency < 31) {
    noTone(pin);
  } else {
    tone(pin, (unsigned int)min(frequency, 65535.0));
  }
}

// A silent buzzer is let go: otherwise the flicker of LEDs on the same GND hums through it.
void emb_quiet(int pin) {
  noTone(pin);
  pinMode(pin, INPUT);
}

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

void setup() {
  pinMode(2, INPUT_PULLUP);
  emb_tm_show(4, 5, true, lround(0));
}

void loop() {
  while (!(digitalRead(2) == LOW)) {
    delay(1);
  }
  var_secondes = 10;
  for (long i1 = 0; i1 < (long)(10); ++i1) {
    emb_tm_show(4, 5, true, lround(var_secondes));
    emb_wait(1);
    var_secondes += -1;
  }
  emb_tm_show(4, 5, true, lround(0));
  emb_tone(6, 880);
  emb_wait(1);
  emb_quiet(6);
}
