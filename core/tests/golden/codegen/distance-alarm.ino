// Scratch2Arduino: Alarme de distance
// Arduino Uno

double var_distance = 0; // distance

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void s2a_tone(int pin, double frequency) {
  if (frequency < 31) {
    noTone(pin);
  } else {
    tone(pin, (unsigned int)min(frequency, 65535.0));
  }
}

// A silent buzzer is let go: otherwise the flicker of LEDs on the same GND hums through it.
void s2a_quiet(int pin) {
  noTone(pin);
  pinMode(pin, INPUT);
}

// HC-SR04: the echo lasts 58 microseconds per centimetre; 400 cm when nothing answers.
double s2a_distance(int trig, int echo) {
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

double s2a_div(double a, double b) {
  return b == 0 ? 0 : a / b;
}

void setup() {
  pinMode(10, OUTPUT);
  pinMode(11, INPUT);
  pinMode(12, OUTPUT);
  pinMode(6, OUTPUT);
  pinMode(9, OUTPUT);
}

void loop() {
  var_distance = s2a_distance(12, 11);
  if (var_distance < 20) {
    analogWrite(9, 255);
    analogWrite(10, 0);
    analogWrite(6, 0);
    s2a_tone(8, 880);
    s2a_wait(0.1);
    s2a_quiet(8);
    s2a_wait(s2a_div(var_distance, 100));
  } else {
    analogWrite(9, 0);
    analogWrite(10, 255);
    analogWrite(6, 0);
    s2a_wait(0.1);
  }
}
