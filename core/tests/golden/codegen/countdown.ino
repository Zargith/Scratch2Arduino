// Scratch2Arduino: Compte à rebours
// Arduino Uno

double var_secondes = 0; // secondes

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void s2a_tone(int pin, double frequency) {
  if (frequency < 31) {
    noTone(pin);
  } else {
    tone(pin, (unsigned int)min(frequency, 65535.0));
  }
}

// A silent buzzer is let go: otherwise the flicker of LEDs on the same GND hums through it.
void s2a_quiet(int pin) {
  noTone(pin);
  pinMode(pin, INPUT);
}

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

void setup() {
  pinMode(2, INPUT_PULLUP);
  s2a_tm_show(4, 5, true, lround(0));
}

void loop() {
  while (!(digitalRead(2) == LOW)) {
    delay(1);
  }
  var_secondes = 10;
  for (long i1 = 0; i1 < (long)(10); ++i1) {
    s2a_tm_show(4, 5, true, lround(var_secondes));
    s2a_wait(1);
    var_secondes += -1;
  }
  s2a_tm_show(4, 5, true, lround(0));
  s2a_tone(6, 880);
  s2a_wait(1);
  s2a_quiet(6);
}
