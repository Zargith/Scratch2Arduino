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
