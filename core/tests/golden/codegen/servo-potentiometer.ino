// Scratch2Arduino: Potentiomètre et servomoteur
// Arduino Uno

#include <Servo.h>

Servo s2a_servo_9;

double var_angle = 0; // angle

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

double s2a_map(double value, double fromLow, double fromHigh, double toLow, double toHigh) {
  if (fromHigh == fromLow) {
    return toLow;
  }
  return toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}

void setup() {
  pinMode(A0, INPUT);
  s2a_servo_9.attach(9);
}

void loop() {
  var_angle = s2a_map((analogRead(A0) * 100.0 / 1023.0), 0, 100, 0, 180);
  s2a_servo_9.write(constrain((int)(var_angle), 0, 180));
  s2a_wait(0.05);
}
