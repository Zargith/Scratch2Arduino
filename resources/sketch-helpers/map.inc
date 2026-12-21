double s2a_map(double value, double fromLow, double fromHigh, double toLow, double toHigh) {
  if (fromHigh == fromLow) {
    return toLow;
  }
  return toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}
