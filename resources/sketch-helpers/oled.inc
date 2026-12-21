void s2a_oled_line(int row, const String& text) {
  char line[17];
  for (unsigned int i = 0; i < 16; i++) {
    line[i] = i < text.length() ? text[i] : ' ';
  }
  line[16] = '\0';
  s2a_oled.drawString(0, row - 1, line);
}
