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
