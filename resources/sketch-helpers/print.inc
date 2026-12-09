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
