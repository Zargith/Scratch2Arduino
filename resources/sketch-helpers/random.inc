long s2a_random(double from, double to) {
  long low = (long)min(from, to);
  long high = (long)max(from, to);
  return random(low, high + 1);
}
