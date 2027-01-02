// Emboîte: Alarme de distance
// Arduino Uno

#include "my_code.h" // My code

double var_distance = 0; // distance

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

// HC-SR04: the echo lasts 58 microseconds per centimetre; 400 cm when nothing answers.
double emb_distance(int trig, int echo) {
  digitalWrite(trig, LOW);
  delayMicroseconds(2);
  digitalWrite(trig, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig, LOW);
  unsigned long duration = pulseIn(echo, HIGH, 25000UL);
  if (duration == 0) {
    return 400;
  }
  return min(duration / 58.0, 400.0);
}

void setup() {
  pinMode(10, OUTPUT);
  pinMode(11, INPUT);
  pinMode(12, OUTPUT);
  pinMode(6, OUTPUT);
  pinMode(9, OUTPUT);
}

void loop() {
  var_distance = moyenne(emb_distance(12, 11));
  if (var_distance < 20) {
    analogWrite(9, 255);
    analogWrite(10, 0);
    analogWrite(6, 0);
    emb_tone(8, 880);
    emb_wait(0.05);
    emb_quiet(8);
    emb_wait(pauseEntreBips(var_distance));
  } else {
    analogWrite(9, 0);
    analogWrite(10, 255);
    analogWrite(6, 0);
    emb_wait(0.1);
  }
}
