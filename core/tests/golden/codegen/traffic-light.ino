// Scratch2Arduino: Feu tricolore
// Arduino Uno

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

// Functions ("define" blocks), run by the "call" blocks.
void s2a_function_feu_vert();
void s2a_function_feu_orange();
void s2a_function_feu_rouge();

void s2a_function_feu_vert() {
  digitalWrite(12, LOW);
  digitalWrite(11, LOW);
  digitalWrite(10, HIGH);
}

void s2a_function_feu_orange() {
  digitalWrite(12, LOW);
  digitalWrite(11, HIGH);
  digitalWrite(10, LOW);
}

void s2a_function_feu_rouge() {
  digitalWrite(12, HIGH);
  digitalWrite(11, LOW);
  digitalWrite(10, LOW);
}

void setup() {
  pinMode(10, OUTPUT);
  pinMode(11, OUTPUT);
  pinMode(12, OUTPUT);
}

void loop() {
  s2a_function_feu_vert();
  s2a_wait(3);
  s2a_function_feu_orange();
  s2a_wait(1);
  s2a_function_feu_rouge();
  s2a_wait(3);
}
