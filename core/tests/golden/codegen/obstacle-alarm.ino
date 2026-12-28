// Emboîte: Détecteur d'obstacle
// Arduino Uno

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
  pinMode(4, INPUT_PULLUP);
  pinMode(8, OUTPUT);
}

void loop() {
  if (digitalRead(4) == LOW) {
    digitalWrite(8, HIGH);
    emb_tone(6, 1200);
  } else {
    digitalWrite(8, LOW);
    emb_quiet(6);
  }
}
