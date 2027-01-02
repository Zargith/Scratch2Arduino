// I2C LCD modules use the address 0x27 or 0x3F.
void emb_lcd_begin() {
  Wire.begin();
  Wire.beginTransmission(0x27);
  const bool first = Wire.endTransmission() == 0;
  emb_lcd = new LiquidCrystal_I2C(first ? 0x27 : 0x3F, 16, 2);
  emb_lcd->init();
  emb_lcd->backlight();
}

void emb_lcd_line(int row, const String& text) {
  emb_lcd->setCursor(0, row - 1);
  for (unsigned int i = 0; i < 16; i++) {
    emb_lcd->print(i < text.length() ? text[i] : ' ');
  }
}
