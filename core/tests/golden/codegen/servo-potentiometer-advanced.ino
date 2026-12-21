// Scratch2Arduino: Potentiomètre et servomoteur
// Arduino Uno

#include <Servo.h>

#include "my_code.h" // My code

Servo s2a_servo_9;

double var_angle = 0; // angle

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void setup() {
  pinMode(A0, INPUT);
  s2a_servo_9.attach(9);
}

void loop() {
  var_angle = angleLisse((analogRead(A0) * 100.0 / 1023.0));
  s2a_servo_9.write(constrain((int)(var_angle), 0, 180));
  s2a_wait(0.02);
}
