// Scratch2Arduino: Feu tricolore
// Arduino Uno

#include "my_code.h" // My code

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void setup() {
}

void loop() {
  feux(0, 0, 1);
  s2a_wait(3);
  clignoterOrange(3);
  feux(1, 0, 0);
  s2a_wait(3);
}
