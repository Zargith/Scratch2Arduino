void emb_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}
