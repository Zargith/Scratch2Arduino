// Scratch2Arduino: Alarme de mouvement
// Arduino Uno

double var_passages = 0; // passages

void s2a_print(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    Serial.println((long)value);
  } else {
    Serial.println(value, 2);
  }
}

void s2a_print(const String& value) {
  Serial.println(value);
}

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
  Serial.begin(9600);
  pinMode(3, INPUT);
  pinMode(8, OUTPUT);
}

void loop() {
  if (digitalRead(3) == HIGH) {
    var_passages += 1;
    s2a_print(var_passages);
    digitalWrite(8, HIGH);
    for (long i1 = 0; i1 < (long)(3); ++i1) {
      s2a_tone(6, 988);
      s2a_wait(0.15);
      s2a_quiet(6);
      s2a_wait(0.15);
    }
    while (!(!(digitalRead(3) == HIGH))) {
      delay(1);
    }
    digitalWrite(8, LOW);
  }
}
