// Emboîte: Variateur ESP32
// ESP32 (DevKit)

double var_lumiere = 0; // lumiere

void emb_print(double value) {
  if (value == floor(value) && fabs(value) < 2000000000.0) {
    Serial.println((long)value);
  } else {
    Serial.println(value, 2);
  }
}

void emb_print(const String& value) {
  Serial.println(value);
}

double emb_map(double value, double fromLow, double fromHigh, double toLow, double toHigh) {
  if (fromHigh == fromLow) {
    return toLow;
  }
  return toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}

// Every script runs a little, then lets the others run (as in Scratch):
// a wait gives way to the other scripts instead of stopping the board.
struct EmbTask {
  unsigned int line;
  unsigned long wake;
};
#define EMB_START(t) if ((t)->line == 0xFFFF) return; switch ((t)->line) { case 0:
#define EMB_END(t) } (t)->line = 0xFFFF
#define EMB_YIELD(t) do { (t)->line = __LINE__; return; case __LINE__:; } while (0)
#define EMB_WAIT(t, seconds) do { (t)->wake = millis() + emb_ms(seconds); (t)->line = __LINE__; case __LINE__: if ((long)(millis() - (t)->wake) < 0) return; } while (0)
#define EMB_WAIT_UNTIL(t, condition) do { (t)->line = __LINE__; case __LINE__: if (!(condition)) return; } while (0)

unsigned long emb_ms(double seconds) {
  return seconds > 0 ? (unsigned long)(seconds * 1000.0) : 0;
}

EmbTask emb_task1;
void emb_script1() {
  EmbTask* const task = &emb_task1;
  EMB_START(task);
  for (;;) {
    digitalWrite(2, HIGH);
    EMB_WAIT(task, 0.5);
    digitalWrite(2, LOW);
    EMB_WAIT(task, 0.5);
    EMB_YIELD(task);
  }
  EMB_END(task);
}

EmbTask emb_task2;
void emb_script2() {
  EmbTask* const task = &emb_task2;
  EMB_START(task);
  for (;;) {
    var_lumiere = emb_map((analogRead(34) * 100.0 / 1023.0), 0, 100, 0, 255);
    analogWrite(25, constrain((int)(var_lumiere), 0, 255));
    emb_print(var_lumiere);
    EMB_WAIT(task, 0.1);
    EMB_YIELD(task);
  }
  EMB_END(task);
}

void setup() {
  Serial.begin(9600);
  pinMode(2, OUTPUT);
  pinMode(25, OUTPUT);
  pinMode(34, INPUT);
  analogReadResolution(10); // 0-1023, as on the Arduino boards
}

void loop() {
  emb_script1();
  emb_script2();
}
