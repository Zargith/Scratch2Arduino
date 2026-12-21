void s2a_stepper(int in1, int in2, int in3, int in4, double degrees, double rpm) {
  static const byte phases[4] = {0b1100, 0b0110, 0b0011, 0b1001};
  const int pins[4] = {in1, in2, in3, in4};
  const long steps = lround(degrees * 2048.0 / 360.0);
  const unsigned long pause = 60000000UL / ((unsigned long)constrain(round(rpm), 1.0, 15.0) * 2048UL);
  int phase = 0;
  for (long done = 0; done < labs(steps); done++) {
    phase = (phase + (steps > 0 ? 1 : 3)) % 4;
    for (int i = 0; i < 4; i++) {
      digitalWrite(pins[i], (phases[phase] >> (3 - i)) & 1 ? HIGH : LOW);
    }
    delay(pause / 1000);
    delayMicroseconds(pause % 1000);
  }
  for (int i = 0; i < 4; i++) {
    digitalWrite(pins[i], LOW); // coils off
  }
}
