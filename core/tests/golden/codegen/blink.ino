// Emboîte: Clignotant
// Arduino Uno

void emb_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  emb_wait(1);
  digitalWrite(LED_BUILTIN, LOW);
  emb_wait(1);
}
