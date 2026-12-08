// Scratch2Arduino: Bouton et LED
// Arduino Uno

#include "my_code.h" // My code

void setup() {
  pinMode(8, OUTPUT);
}

void loop() {
  surveillerBouton();
  if (lampe == 1) {
    digitalWrite(8, HIGH);
  } else {
    digitalWrite(8, LOW);
  }
}
