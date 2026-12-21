// MAX7219 8x8 LED matrix: one byte per row, the left column is the high bit.
void s2a_matrix_send(int din, int clk, int cs, byte reg, byte data) {
  digitalWrite(cs, LOW);
  shiftOut(din, clk, MSBFIRST, reg);
  shiftOut(din, clk, MSBFIRST, data);
  digitalWrite(cs, HIGH);
}

// Settings sent again with each picture: a voltage dip (buzzer, motor) can reset the chip.
void s2a_matrix_settings(int din, int clk, int cs) {
  s2a_matrix_send(din, clk, cs, 0x0F, 0);
  s2a_matrix_send(din, clk, cs, 0x09, 0);
  s2a_matrix_send(din, clk, cs, 0x0A, 4);
  s2a_matrix_send(din, clk, cs, 0x0B, 7);
  s2a_matrix_send(din, clk, cs, 0x0C, 1);
}

void s2a_matrix_init(int din, int clk, int cs) {
  digitalWrite(cs, HIGH);
  s2a_matrix_settings(din, clk, cs);
  for (byte row = 1; row <= 8; row++) {
    s2a_matrix_send(din, clk, cs, row, 0);
  }
}

void s2a_matrix_image(int din, int clk, int cs, byte* rows, const byte* image) {
  s2a_matrix_settings(din, clk, cs);
  for (byte row = 0; row < 8; row++) {
    rows[row] = image[row];
    s2a_matrix_send(din, clk, cs, row + 1, rows[row]);
  }
}

void s2a_matrix_dot(int din, int clk, int cs, byte* rows, double x, double y, bool on) {
  const int column = (int)x;
  const int row = (int)y;
  if (column < 1 || column > 8 || row < 1 || row > 8) {
    return;
  }
  const byte bit = 0x80 >> (column - 1);
  rows[row - 1] = on ? (rows[row - 1] | bit) : (rows[row - 1] & ~bit);
  s2a_matrix_send(din, clk, cs, row, rows[row - 1]);
}
