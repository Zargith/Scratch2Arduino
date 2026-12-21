// Scratch2Arduino: Clignotant
// Arduino Uno

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  s2a_wait(1);
  digitalWrite(LED_BUILTIN, LOW);
  s2a_wait(1);
}
