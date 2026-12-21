// Scratch2Arduino: Clignotant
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
  sos();
  s2a_wait(2);
}
