// Emboîte: Alarme de mouvement
// Arduino Uno

double var_passages = 0; // passages

void emb_print(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    Serial.println((long)value);
  } else {
    Serial.println(value, 2);
  }
}

void emb_print(const String& value) {
  Serial.println(value);
}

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

void setup() {
  Serial.begin(9600);
  pinMode(3, INPUT);
  pinMode(8, OUTPUT);
}

void loop() {
  if (digitalRead(3) == HIGH) {
    var_passages += 1;
    emb_print(var_passages);
    digitalWrite(8, HIGH);
    for (long i1 = 0; i1 < (long)(3); ++i1) {
      emb_tone(6, 988);
      emb_wait(0.15);
      emb_quiet(6);
      emb_wait(0.15);
    }
    while (!(!(digitalRead(3) == HIGH))) {
      delay(1);
    }
    digitalWrite(8, LOW);
  }
}
