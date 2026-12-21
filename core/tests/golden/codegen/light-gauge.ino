// Scratch2Arduino: Jauge lumineuse
// Arduino Uno

#include <Adafruit_NeoPixel.h>

Adafruit_NeoPixel s2a_strip_5(8, 5, NEO_GRB + NEO_KHZ800);

double var_LED_allumees = 0; // LED allumées
double var_i = 1; // i

void s2a_wait(double seconds) {
  if (seconds > 0) {
    delay((unsigned long)(seconds * 1000.0));
  }
}

void s2a_pixel(Adafruit_NeoPixel& strip, double number, uint32_t colour) {
  if (number >= 1 && number <= strip.numPixels()) {
    strip.setPixelColor((int)number - 1, colour);
  }
}

double s2a_map(double value, double fromLow, double fromHigh, double toLow, double toHigh) {
  if (fromHigh == fromLow) {
    return toLow;
  }
  return toLow + (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow);
}

void setup() {
  pinMode(A0, INPUT);
  s2a_strip_5.begin();
  s2a_strip_5.setBrightness(64); // full brightness dazzles and draws too much current
  s2a_strip_5.show();
}

void loop() {
  var_LED_allumees = s2a_map((analogRead(A0) * 100.0 / 1023.0), 0, 100, 0, 8);
  s2a_strip_5.fill(s2a_strip_5.Color(0, 0, 0));
  s2a_strip_5.show();
  var_i = 1;
  for (long i1 = 0; i1 < (long)(var_LED_allumees); ++i1) {
    s2a_pixel(s2a_strip_5, var_i, s2a_strip_5.Color(0, 255, 0));
    s2a_strip_5.show();
    var_i += 1;
  }
  s2a_wait(0.1);
}
