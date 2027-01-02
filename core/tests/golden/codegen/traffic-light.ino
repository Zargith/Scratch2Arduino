// Emboîte: Feu tricolore
// Arduino Uno

void emb_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

// Functions ("define" blocks), run by the "call" blocks.
void emb_function_feu_vert();
void emb_function_feu_orange();
void emb_function_feu_rouge();

void emb_function_feu_vert() {
  digitalWrite(12, LOW);
  digitalWrite(11, LOW);
  digitalWrite(10, HIGH);
}

void emb_function_feu_orange() {
  digitalWrite(12, LOW);
  digitalWrite(11, HIGH);
  digitalWrite(10, LOW);
}

void emb_function_feu_rouge() {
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
  emb_function_feu_vert();
  emb_wait(3);
  emb_function_feu_orange();
  emb_wait(1);
  emb_function_feu_rouge();
  emb_wait(3);
}
