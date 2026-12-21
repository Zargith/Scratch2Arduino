// Scratch2Arduino: Variateur ESP32
// ESP32 (DevKit)

double var_lumiere = 0; // lumiere

void s2a_print(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    Serial.println((long)value);
  } else {
    Serial.println(value, 2);
  }
}

void s2a_print(const String& value) {
  Serial.println(value);
}

double s2a_map(double value, double fromLow, double fromHigh, double toLow, double toHigh) {
  if (fromHigh == fromLow) {
    return toLow;
  }
  return toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}

// Every script runs a little, then lets the others run (as in Scratch):
// a wait gives way to the other scripts instead of stopping the board.
struct S2ATask {
  unsigned int line;
  unsigned long wake;
};
#define S2A_START(t) if ((t)->line == 0xFFFF) return; switch ((t)->line) { case 0:
#define S2A_END(t) } (t)->line = 0xFFFF
#define S2A_YIELD(t) do { (t)->line = __LINE__; return; case __LINE__:; } while (0)
#define S2A_WAIT(t, seconds) do { (t)->wake = millis() + s2a_ms(seconds); (t)->line = __LINE__; case __LINE__: if ((long)(millis() - (t)->wake) < 0) return; } while (0)
#define S2A_WAIT_UNTIL(t, condition) do { (t)->line = __LINE__; case __LINE__: if (!(condition)) return; } while (0)

unsigned long s2a_ms(double seconds) {
  return seconds > 0 ? (unsigned long)(seconds * 1000.0) : 0;
}

S2ATask s2a_task1;
void s2a_script1() {
  S2ATask* const task = &s2a_task1;
  S2A_START(task);
  for (;;) {
    digitalWrite(2, HIGH);
    S2A_WAIT(task, 0.5);
    digitalWrite(2, LOW);
    S2A_WAIT(task, 0.5);
    S2A_YIELD(task);
  }
  S2A_END(task);
}

S2ATask s2a_task2;
void s2a_script2() {
  S2ATask* const task = &s2a_task2;
  S2A_START(task);
  for (;;) {
    var_lumiere = s2a_map((analogRead(34) * 100.0 / 1023.0), 0, 100, 0, 255);
    analogWrite(25, constrain((int)(var_lumiere), 0, 255));
    s2a_print(var_lumiere);
    S2A_WAIT(task, 0.1);
    S2A_YIELD(task);
  }
  S2A_END(task);
}

void setup() {
  Serial.begin(9600);
  pinMode(2, OUTPUT);
  pinMode(25, OUTPUT);
  pinMode(34, INPUT);
  analogReadResolution(10); // 0-1023, as on the Arduino boards
}

void loop() {
  s2a_script1();
  s2a_script2();
}
