// Scratch2Arduino: Joystick et LED
// Arduino Uno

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

void setup() {
  pinMode(10, OUTPUT);
  pinMode(11, OUTPUT);
  pinMode(2, INPUT_PULLUP);
  pinMode(8, OUTPUT);
  pinMode(9, OUTPUT);
  pinMode(A0, INPUT);
  pinMode(A1, INPUT);
}

void loop() {
  if (analogRead(A1) < 256) {
    digitalWrite(8, HIGH);
  } else {
    digitalWrite(8, LOW);
  }
  if (analogRead(A1) > 767) {
    digitalWrite(9, HIGH);
  } else {
    digitalWrite(9, LOW);
  }
  if (analogRead(A0) < 256) {
    digitalWrite(10, HIGH);
  } else {
    digitalWrite(10, LOW);
  }
  if (analogRead(A0) > 767) {
    digitalWrite(11, HIGH);
  } else {
    digitalWrite(11, LOW);
  }
  if (digitalRead(2) == LOW) {
    s2a_tone(6, 880);
    s2a_wait(0.1);
    s2a_quiet(6);
  }
}
