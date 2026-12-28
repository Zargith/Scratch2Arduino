// Emboîte live - firmware for the Live mode of Emboîte.
//
// The computer runs the blocks and drives the pins of the board through this text protocol
// (115200 baud, one command per line, ended by '\n'):
//
//   ?               -> "EMB <protocol version>"     (also sent once at start-up)
//   M <pin> <mode>  pin mode: I input, U input with pull-up, O output   -> "ok"
//   D <pin> <0|1>   digital write                                        -> "ok"
//   P <pin> <0-255> PWM write (analogWrite)                              -> "ok"
//   R <pin>         digital read                                         -> "r <pin> <0|1>"
//   A <pin>         analog read                                          -> "a <pin> <0-1023>"
//   T <pin> <hz> <ms> buzzer sound for <ms> milliseconds (0: until stopped),
//                   a frequency of 0 stops it                            -> "ok"
//   S <pin> <0-180> servo angle (the pin is attached to a servo)         -> "ok"
//   U <trig> <echo> HC-SR04 ultrasonic distance in millimetres
//                   (4000 when nothing answers)                          -> "u <trig> <mm>"
//   H <pin> <11|22> DHT11 / DHT22 reading, in tenths of °C and of %
//                   (-9999 when the sensor does not answer)              -> "h <pin> <temp> <humidity>"
//   L <row> <text>  text on line <row> (1-2) of an I2C 16x2 LCD (address 0x27 or 0x3F);
//                   row 0 clears the screen                              -> "ok"
//   C <rs> <e> <d4> <d5> <d6> <d7> <row> <text>  text on line <row> (1-2) of a 16x2 LCD with
//                   16 pins (no I2C module); row 0 clears it              -> "ok"
//   O <row> <text>  text on line <row> (1-8) of an I2C SSD1306 OLED; row 0 clears it -> "ok"
//   N <pin> <count> <index> <r> <g> <b>  colour of LED <index> (1-<count>, 0: all) of a
//                   NeoPixel strip                                       -> "ok"
//   G <din> <clk> <cs> <row> <bits>  row <row> (1-8) of a MAX7219 8x8 LED matrix -> "ok"
//   F <clk> <dio> <number>  a whole number (-999 to 9999) on a TM1637 4-digit display; "F <clk> <dio> -"
//                   turns it off                                         -> "ok"
//   Q <in1> <in2> <in3> <in4> <steps> <rpm>  turns a 28BYJ-48 stepper motor (ULN2003 board) by
//                   <steps> (2048 a turn, negative: the other way) at <rpm> turns a minute (1-15),
//                   then switches its coils off; answers once the move is done   -> "ok"
//   X               every output LOW, no sound, servos released, strip, matrix and
//                   screens cleared                                      -> "ok"
//
// ESP32 and ESP8266 only (Wi-Fi):
//   W <name>\t<password>  joins this Wi-Fi network, now and at every start (saved on the board);
//                   an empty name forgets it. USB only ("! usb" otherwise) -> "ok"
//   V <password>    password of the board's own network "Emboite-xxxx" (8 to 63 characters, saved on
//                   the board, the network restarts with it; empty: back to "emboite-live").
//                   USB only ("! usb" otherwise), "! V" for a wrong length -> "ok"
//   Z <password>    over Wi-Fi and Bluetooth, the first command of a computer (after "?"): the
//                   password of the board's own network. Until it is given, any other command
//                   than "?" answers "! locked". Over Wi-Fi a new connection waits apart and
//                   replaces the computer in use only then; a wrong password closes it and new
//                   connections from that computer are refused for 3 s. Over Bluetooth every Z
//                   is refused for 3 s after a wrong password, twice as long after each next
//                   one (30 s at most)                                    -> "ok" or "! password"
//   I               network state -> "i <access point> <its address> <address on the joined
//                   network, or ->"
//   B               last message of the phone connected over Bluetooth, once -> "b <text>", or
//                   "b" when it sent nothing new
//   Y <text>        sends a line to that phone                           -> "ok"
// Arduino boards (Uno, Nano, Mega), with an HC-05 / HC-06 Bluetooth module:
//   J <rx> <tx> <baud>  the module is wired to these pins (<rx>: the pin that receives, wired to TXD of
//                   the module; <tx>: the pin that sends, wired to RXD), at this speed; saved on the board
//                   and used at once and at every start. "J" alone forgets it (the link stops at the
//                   next start)                                                       -> "ok"
//   K               module settings -> "k <rx> <tx> <baud>", or "k -" when there is none
//   B, Y            as on the ESP32 below, with the phone connected to the module
// The module takes the same commands as USB, from a computer that says "?" first; any other line comes
// from a phone (a Bluetooth terminal app) and is kept for "B". It is a plain serial link, so the board
// cannot know when the computer goes away. The Mega uses its serial ports for 19/18, 17/16 and 15/14,
// other pins and the other boards use SoftwareSerial.
// The ESP32 and the ESP8266 also create their own Wi-Fi network "Emboite-xxxx" (password
// "emboite-live", or the one set with V) and accept the same commands on TCP port 3333 (one
// computer at a time, which must give that password with Z first; it answers "EMB <version>" when
// it connects). W and V are only taken over USB: nobody nearby can change them (audit #175). ESP32 only: B and Y, and a Bluetooth serial device
// (SPP) named "Emboite-xxxx", taking the same commands. A Bluetooth device that starts with "?" is a computer; any other one is a phone (a
// Bluetooth terminal app): its lines are kept for the "B" command. When the computer of a Wi-Fi
// or Bluetooth connection goes away, every output is switched off.
//
// Pins are Arduino pin numbers (A0 is 14 on an Uno). An unknown or malformed command answers
// "! <command>" so that the computer never waits forever; a line longer than kMaxLine answers
// "! too long" (except Y, whose text is cut), numbers have at most 9 digits, and pins 0 and 1
// (the USB link of an Uno, Nano or Mega) are refused. Each answer goes back to where the
// command came from (USB, Wi-Fi or Bluetooth).

#include <Adafruit_NeoPixel.h>
#include <DHT.h>
#include <LiquidCrystal.h>
#include <LiquidCrystal_I2C.h>
#if defined(ARDUINO_ARCH_ESP32)
#include <ESP32Servo.h> // same Servo class, for the ESP32
#else
#include <Servo.h>
#endif
#include <U8x8lib.h>
#include <Wire.h>
#if defined(ARDUINO_ARCH_ESP32) || defined(ARDUINO_ARCH_ESP8266)
#define EMB_WIFI 1
#endif
#if defined(ARDUINO_ARCH_ESP32)
#define EMB_BLUETOOTH 1
#include <BluetoothSerial.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>
#elif defined(ARDUINO_ARCH_ESP8266)
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#elif defined(ARDUINO_ARCH_AVR)
#define EMB_MODULE 1 // HC-05 / HC-06 Bluetooth module on two pins
#include <EEPROM.h>
#include <SoftwareSerial.h>
#endif

const long kBaud = 115200;
const char* const kHello = "EMB 12";
#if defined(EMB_WIFI)
const int kMaxLine = 120; // room for a Wi-Fi name and password
#else
const int kMaxLine = 48;
#endif
const int kMaxPins = 70;
const int kMaxServos = 8;

// A line being received from the computer, over USB, Wi-Fi or Bluetooth.
struct Input {
  Stream* stream;
  char text[kMaxLine + 1];
  int length;
  bool tooLong; // characters were dropped: the line is refused, never run cut (audit #184)
};

Input usb = {&Serial, {0}, 0};
Print* out = &Serial; // where the answer to the command being executed goes

#if defined(EMB_WIFI)
const char* const kAccessPointPassword = "emboite-live"; // until V sets another one
const int kEepromSize = 192;  // ESP8266: home network (0-96), board network password (100-164)
const int kBoardPasswordAt = 100;
char boardPassword[64] = "";  // the password of "Emboite-xxxx", loaded at start
// A new Wi-Fi connection waits here until it gives that password (Z): only then does it replace
// the computer in use, so nobody can kick the child's computer out without it (audit #175).
WiFiClient candidate;
Input waiting = {&candidate, {0}, 0};
bool candidateConnected = false;
unsigned long candidateSince = 0;
// After a wrong password the computer that gave it (its address) is refused for a while; the others
// are not, so a guesser cannot lock the owner out.
const int kRefusedAddresses = 4;
IPAddress refusedAddress[kRefusedAddresses];
unsigned long refusedUntil[kRefusedAddresses];
bool refusedUsed[kRefusedAddresses] = {false, false, false, false};
int nextRefusedSlot = 0;
const unsigned long kCandidateTime = 5000; // ms to give the password
const unsigned long kRefuseTime = 3000;    // ms without new connections from a computer after a wrong password
const unsigned long kBluetoothRefuseMax = 30000; // ms, longest wait between two Bluetooth password tries
const uint16_t kTcpPort = 3333;
WiFiServer server(kTcpPort);
WiFiClient client;
Input network = {&client, {0}, 0};
bool clientConnected = false;
char accessPoint[16] = "Emboite"; // also the Bluetooth name
#endif
#if defined(EMB_MODULE)
// The module's serial link: a serial port of the Mega, or SoftwareSerial (created once its pins are known).
Stream* modulePort = nullptr;
bool moduleSoftware = false; // modulePort is a SoftwareSerial (else a serial port of the Mega)
bool moduleComputer = false; // false: a phone (or nothing yet)
Input module = {nullptr, {0}, 0};
long moduleRx = -1;
long moduleTx = -1;
long moduleBaud = 0;
#endif
#if defined(EMB_BLUETOOTH)
BluetoothSerial bluetoothPort;
Input bluetooth = {&bluetoothPort, {0}, 0};
bool bluetoothConnected = false;
bool bluetoothComputer = false; // false: a phone (or nothing yet)
bool bluetoothUnlocked = false; // the computer gave the board's password (Z)
bool bluetoothRefusing = false;         // after wrong passwords: every Z is refused until...
unsigned long bluetoothRefuseUntil = 0; // ...this time
int bluetoothFailures = 0;              // wrong passwords in a row, over all the connections
#endif
#if defined(EMB_BLUETOOTH) || defined(EMB_MODULE)
char phoneMessage[kMaxLine + 1] = ""; // last line of the phone, until "B" reads it
#endif
bool output[kMaxPins];
Servo servos[kMaxServos];
int servoPins[kMaxServos];
int tonePin = -1;
unsigned long toneEnd = 0; // when a timed sound ends (0: until stopped)

DHT* dht = nullptr;
int dhtPin = -1;
int dhtType = 0;

LiquidCrystal_I2C* lcd = nullptr;
LiquidCrystal* lcd16 = nullptr;
long lcd16Pins[6] = {-1, -1, -1, -1, -1, -1}; // RS, E, D4-D7
U8X8_SSD1306_128X64_NONAME_HW_I2C* oled = nullptr;

Adafruit_NeoPixel strip(0, 6, NEO_GRB + NEO_KHZ800);
int stripPin = -1;

int matrixPins[3] = {-1, -1, -1}; // DIN, CLK, CS

bool i2cDevice(byte address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

void readDht(int pin, int type) {
  if (dht == nullptr || pin != dhtPin || type != dhtType) {
    delete dht;
    dht = new DHT(pin, type == 22 ? DHT22 : DHT11);
    dht->begin();
    dhtPin = pin;
    dhtType = type;
    output[pin] = false;
    delay(type == 22 ? 2000 : 1000); // the first reading needs the sensor to wake up
  }
  const float temperature = dht->readTemperature();
  const float humidity = dht->readHumidity();
  out->print("h ");
  out->print(pin);
  out->print(' ');
  out->print(isnan(temperature) ? -9999L : (long)lround(temperature * 10));
  out->print(' ');
  out->println(isnan(humidity) ? -9999L : (long)lround(humidity * 10));
}

void showOnLcd(int row, const char* text) {
  if (lcd == nullptr) {
    Wire.begin();
    lcd = new LiquidCrystal_I2C(i2cDevice(0x3F) && !i2cDevice(0x27) ? 0x3F : 0x27, 16, 2);
    lcd->init();
    lcd->backlight();
  }
  if (row <= 0) {
    lcd->clear();
    return;
  }
  lcd->setCursor(0, row > 2 ? 1 : row - 1);
  int i = 0;
  for (; i < 16 && text[i] != '\0'; i++) {
    lcd->print(text[i]);
  }
  for (; i < 16; i++) {
    lcd->print(' ');
  }
}

void showOnLcd16(const long* pins, int row, const char* text) {
  bool same = lcd16 != nullptr;
  for (int i = 0; i < 6; i++) {
    same = same && lcd16Pins[i] == pins[i];
  }
  if (!same) {
    delete lcd16;
    lcd16 = new LiquidCrystal(pins[0], pins[1], pins[2], pins[3], pins[4], pins[5]);
    for (int i = 0; i < 6; i++) {
      lcd16Pins[i] = pins[i];
      output[pins[i]] = false; // the screen owns its pins
    }
    lcd16->begin(16, 2);
  }
  if (row <= 0) {
    lcd16->clear();
    return;
  }
  lcd16->setCursor(0, row > 2 ? 1 : row - 1);
  int i = 0;
  for (; i < 16 && text[i] != '\0'; i++) {
    lcd16->print(text[i]);
  }
  for (; i < 16; i++) {
    lcd16->print(' ');
  }
}

void showOnOled(int row, const char* text) {
  if (oled == nullptr) {
    oled = new U8X8_SSD1306_128X64_NONAME_HW_I2C(U8X8_PIN_NONE);
    oled->begin();
    oled->setFont(u8x8_font_chroma48medium8_r);
    oled->clear();
  }
  if (row <= 0) {
    oled->clear();
    return;
  }
  char padded[17];
  int i = 0;
  for (; i < 16 && text[i] != '\0'; i++) {
    padded[i] = text[i];
  }
  for (; i < 16; i++) {
    padded[i] = ' ';
  }
  padded[16] = '\0';
  oled->drawString(0, row > 8 ? 7 : row - 1, padded);
}

void setPixels(int pin, int count, int index, int red, int green, int blue) {
  if (pin != stripPin || count != (int)strip.numPixels()) {
    strip.clear();
    strip.show();
    strip.updateLength(count);
    strip.setPin(pin);
    strip.begin();
    strip.setBrightness(64); // full brightness dazzles and draws too much current
    stripPin = pin;
    output[pin] = false;
  }
  const uint32_t colour = strip.Color(red, green, blue);
  if (index <= 0) {
    strip.fill(colour);
  } else if (index <= count) {
    strip.setPixelColor(index - 1, colour);
  }
  strip.show();
}

void matrixSend(byte reg, byte data) {
  digitalWrite(matrixPins[2], LOW);
  shiftOut(matrixPins[0], matrixPins[1], MSBFIRST, reg);
  shiftOut(matrixPins[0], matrixPins[1], MSBFIRST, data);
  digitalWrite(matrixPins[2], HIGH);
}

void matrixSettings() {
  matrixSend(0x0F, 0); // no test mode
  matrixSend(0x09, 0); // no digit decoding
  matrixSend(0x0A, 4); // intensity
  matrixSend(0x0B, 7); // all 8 rows
  matrixSend(0x0C, 1); // on
}

void matrixRow(int din, int clk, int cs, int row, int bits) {
  if (din != matrixPins[0] || clk != matrixPins[1] || cs != matrixPins[2]) {
    matrixPins[0] = din;
    matrixPins[1] = clk;
    matrixPins[2] = cs;
    for (int i = 0; i < 3; i++) {
      pinMode(matrixPins[i], OUTPUT);
      output[matrixPins[i]] = false;
    }
    digitalWrite(cs, HIGH);
    matrixSettings();
    for (int i = 1; i <= 8; i++) {
      matrixSend(i, 0);
    }
  } else if (row == 1) {
    matrixSettings(); // a voltage dip (buzzer, motor) can reset the chip: set it again with each picture
  }
  matrixSend(row, bits);
}

// Text after the first number of a command ("L 1 Hello" -> "Hello").
const char* textAfter(const char* command, int position) {
  if (command[position] == ' ') {
    position++;
  }
  return command + position;
}

// Gives the pin back to digitalWrite/analogWrite when a servo was using it.
void releaseServo(int pin) {
  for (int i = 0; i < kMaxServos; i++) {
    if (servoPins[i] == pin) {
      servos[i].detach();
      servoPins[i] = -1;
    }
  }
}

bool writeServo(int pin, int angle) {
  int free = -1;
  for (int i = 0; i < kMaxServos; i++) {
    if (servoPins[i] == pin) {
      servos[i].write(angle);
      return true;
    }
    if (servoPins[i] < 0 && free < 0) {
      free = i;
    }
  }
  if (free < 0) {
    return false;
  }
  servoPins[free] = pin;
  output[pin] = false;
  servos[free].attach(pin);
  servos[free].write(angle);
  return true;
}

// A silent buzzer is let go: otherwise the flicker of LEDs on the same GND hums through it.
void stopTone() {
  if (tonePin >= 0) {
    noTone(tonePin);
    pinMode(tonePin, INPUT);
    output[tonePin] = false;
    tonePin = -1;
  }
}

long distanceMillimetres(int trig, int echo) {
  pinMode(trig, OUTPUT);
  pinMode(echo, INPUT);
  output[trig] = true;
  digitalWrite(trig, LOW);
  delayMicroseconds(2);
  digitalWrite(trig, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig, LOW);
  const unsigned long duration = pulseIn(echo, HIGH, 25000UL);
  if (duration == 0) {
    return 4000;
  }
  return min((long)(duration * 10UL / 58UL), 4000L);
}

void reply(const char* text) {
  out->println(text);
}

void reply(char kind, int pin, long value) {
  out->print(kind);
  out->print(' ');
  out->print(pin);
  out->print(' ');
  out->println(value);
}

// Reads the next integer of `text` starting at `*position`; false when there is none.
// TM1637 4-digit display: its two-wire link driven by hand (the module has pull-ups: a pin left as
// an input reads high), the same in uploaded programs and in the Live firmware.
void emb_tm_bit(int pin, bool high) {
  if (high) {
    pinMode(pin, INPUT);
  } else {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }
  delayMicroseconds(5);
}

void emb_tm_start(int clk, int dio) {
  emb_tm_bit(clk, true);
  emb_tm_bit(dio, true);
  emb_tm_bit(dio, false);
}

void emb_tm_stop(int clk, int dio) {
  emb_tm_bit(clk, false);
  emb_tm_bit(dio, false);
  emb_tm_bit(clk, true);
  emb_tm_bit(dio, true);
}

void emb_tm_byte(int clk, int dio, byte value) {
  for (int i = 0; i < 8; i++) {
    emb_tm_bit(clk, false);
    emb_tm_bit(dio, value & 1);
    value >>= 1;
    emb_tm_bit(clk, true);
  }
  emb_tm_bit(clk, false); // the display acknowledges
  emb_tm_bit(dio, true);
  emb_tm_bit(clk, true);
  emb_tm_bit(clk, false);
}

// A whole number from -999 to 9999 on the right of the display ("----" when it does not fit);
// show false turns the display off.
void emb_tm_show(int clk, int dio, bool show, long value) {
  static const byte digits[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
  byte segments[4] = {0, 0, 0, 0};
  if (show && (value > 9999 || value < -999)) {
    for (int i = 0; i < 4; i++) {
      segments[i] = 0x40;
    }
  } else if (show) {
    const bool negative = value < 0;
    unsigned long rest = labs(value);
    int i = 3;
    do {
      segments[i--] = digits[rest % 10];
      rest /= 10;
    } while (rest > 0 && i >= 0);
    if (negative && i >= 0) {
      segments[i] = 0x40;
    }
  }
  emb_tm_start(clk, dio);
  emb_tm_byte(clk, dio, 0x40); // the digits follow one another
  emb_tm_stop(clk, dio);
  emb_tm_start(clk, dio);
  emb_tm_byte(clk, dio, 0xC0); // from the first digit
  for (int i = 0; i < 4; i++) {
    emb_tm_byte(clk, dio, segments[i]);
  }
  emb_tm_stop(clk, dio);
  emb_tm_start(clk, dio);
  emb_tm_byte(clk, dio, show ? 0x8F : 0x80); // on at full brightness, or off
  emb_tm_stop(clk, dio);
}

// 28BYJ-48 stepper motor through a ULN2003 board: two coils on at a time, one phase further at each
// step (the same steps as the uploaded programs, emb_stepper in core/src/codegen.cpp).
void stepMotor(const int pins[4], long steps, long rpm) {
  static const byte kPhases[4] = {0b1100, 0b0110, 0b0011, 0b1001};
  rpm = constrain(rpm, 1L, 15L);
  const unsigned long pause = 60000000UL / ((unsigned long)rpm * 2048UL); // microseconds a step
  for (int i = 0; i < 4; i++) {
    releaseServo(pins[i]);
    pinMode(pins[i], OUTPUT);
    output[pins[i]] = true;
  }
  int phase = 0;
  for (long done = 0; done < labs(steps); done++) {
    phase = (phase + (steps > 0 ? 1 : 3)) % 4;
    for (int i = 0; i < 4; i++) {
      digitalWrite(pins[i], (kPhases[phase] >> (3 - i)) & 1 ? HIGH : LOW);
    }
    delay(pause / 1000);
    delayMicroseconds(pause % 1000);
  }
  for (int i = 0; i < 4; i++) {
    digitalWrite(pins[i], LOW); // coils off: the motor and the ULN2003 stay cool
  }
}

bool readNumber(const char* text, int* position, long* value) {
  while (text[*position] == ' ') {
    (*position)++;
  }
  bool negative = false;
  if (text[*position] == '-') {
    negative = true;
    (*position)++;
  }
  if (text[*position] < '0' || text[*position] > '9') {
    return false;
  }
  long result = 0;
  int digits = 0;
  while (text[*position] >= '0' && text[*position] <= '9') {
    if (++digits > 9) {
      return false; // would overflow a 32-bit long ("D 4294967309 1" wrapped to pin 13, audit #184)
    }
    result = result * 10 + (text[*position] - '0');
    (*position)++;
  }
  *value = negative ? -result : result;
  return true;
}

bool validPin(long pin) {
#if defined(__AVR__) && !defined(USBCON) && !defined(ARDUINO_ARCH_MEGAAVR)
  // (the Leonardo and the Micro have their own USB, the Nano Every a USB chip on another serial port)
  if (pin == 0 || pin == 1) {
    return false; // RX and TX of the USB link with the computer (Uno, Nano, Mega): taking one cuts Live
  }
#endif
#if defined(ARDUINO_ARCH_ESP8266)
  if (pin == A0) {
    return true; // the only analog input, after the digital pins
  }
#endif
#if defined(EMB_MODULE)
  if (pin >= 0 && (pin == moduleRx || pin == moduleTx)) {
    return false; // the Bluetooth module's link: a block must not take it over
  }
#endif
  return pin >= 0 && pin < kMaxPins && pin < NUM_DIGITAL_PINS;
}

#if defined(EMB_WIFI)
// The home network, kept on the board: Preferences (ESP32) or EEPROM (ESP8266).
// The name used up to 1.5.0 stays: renaming it would lose the home network and the password saved on an ESP32.
const char* const kPreferences = "s2a";

void saveNetwork(const String& name, const String& password) {
#if defined(ARDUINO_ARCH_ESP32)
  Preferences settings;
  settings.begin(kPreferences, false);
  settings.putString("ssid", name);
  settings.putString("password", password);
  settings.end();
#else
  EEPROM.begin(kEepromSize);
  EEPROM.write(0, 'S'); // written by this firmware
  for (int i = 0; i < 32; i++) {
    EEPROM.write(1 + i, i < (int)name.length() ? name[i] : 0);
  }
  for (int i = 0; i < 64; i++) {
    EEPROM.write(33 + i, i < (int)password.length() ? password[i] : 0);
  }
  EEPROM.end();
#endif
}

void loadNetwork(String& name, String& password) {
#if defined(ARDUINO_ARCH_ESP32)
  Preferences settings;
  settings.begin(kPreferences, true);
  name = settings.getString("ssid", "");
  password = settings.getString("password", "");
  settings.end();
#else
  name = "";
  password = "";
  EEPROM.begin(kEepromSize);
  if (EEPROM.read(0) == 'S') {
    for (int i = 0; i < 32 && EEPROM.read(1 + i) != 0; i++) {
      name += (char)EEPROM.read(1 + i);
    }
    for (int i = 0; i < 64 && EEPROM.read(33 + i) != 0; i++) {
      password += (char)EEPROM.read(33 + i);
    }
  }
  EEPROM.end();
#endif
}

// The password of the board's own network: "" when none was set (kAccessPointPassword is used).
void loadBoardPassword() {
  String password;
#if defined(ARDUINO_ARCH_ESP32)
  Preferences settings;
  settings.begin(kPreferences, true);
  password = settings.getString("appassword", "");
  settings.end();
#else
  EEPROM.begin(kEepromSize);
  if (EEPROM.read(kBoardPasswordAt) == 'P') {
    for (int i = 0; i < 63 && EEPROM.read(kBoardPasswordAt + 1 + i) != 0; i++) {
      password += (char)EEPROM.read(kBoardPasswordAt + 1 + i);
    }
  }
  EEPROM.end();
#endif
  const String used = password.length() >= 8 ? password : String(kAccessPointPassword);
  strncpy(boardPassword, used.c_str(), sizeof(boardPassword) - 1);
  boardPassword[sizeof(boardPassword) - 1] = '\0';
}

// V: saves the password of the board's own network ("" goes back to the default) and restarts
// that network with it. False when it is not 8 to 63 characters long (WPA2).
bool setBoardPassword(const char* text) {
  const int length = strlen(text);
  if (length != 0 && (length < 8 || length > 63)) {
    return false;
  }
  const char* used = length == 0 ? kAccessPointPassword : text;
  if (strcmp(used, boardPassword) == 0) {
    return true; // already the one: no write (the flash wears out), no network restart
  }
#if defined(ARDUINO_ARCH_ESP32)
  Preferences settings;
  settings.begin(kPreferences, false);
  settings.putString("appassword", text);
  settings.end();
#else
  EEPROM.begin(kEepromSize);
  EEPROM.write(kBoardPasswordAt, 'P');
  for (int i = 0; i < 63; i++) {
    EEPROM.write(kBoardPasswordAt + 1 + i, i < length ? text[i] : 0);
  }
  EEPROM.end();
#endif
  strncpy(boardPassword, used, sizeof(boardPassword) - 1);
  boardPassword[sizeof(boardPassword) - 1] = '\0';
  // On the channel of the joined home network: another one would drop that link.
  WiFi.softAP(accessPoint, boardPassword, WiFi.status() == WL_CONNECTED ? WiFi.channel() : 1);
  return true;
}

// "name<TAB>password": saved on the board, joined now and at every start.
void joinNetwork(const char* text) {
  String name = text;
  String password;
  const int tab = name.indexOf('\t');
  if (tab >= 0) {
    password = name.substring(tab + 1);
    name = name.substring(0, tab);
  }
  saveNetwork(name, password);
  WiFi.disconnect();
  if (name.length() > 0) {
    WiFi.begin(name.c_str(), password.c_str());
  }
}

void networkState() {
  out->print("i ");
  out->print(accessPoint);
  out->print(' ');
  out->print(WiFi.softAPIP());
  out->print(' ');
  if (WiFi.status() == WL_CONNECTED) {
    out->println(WiFi.localIP());
  } else {
    out->println('-');
  }
}

void startWifi() {
  WiFi.mode(WIFI_AP_STA);
  uint8_t mac[6];
  WiFi.softAPmacAddress(mac);
  snprintf(accessPoint, sizeof(accessPoint), "Emboite-%02X%02X", mac[4], mac[5]);
  loadBoardPassword();
  WiFi.softAP(accessPoint, boardPassword);
  String name;
  String password;
  loadNetwork(name, password);
  if (name.length() > 0) {
    WiFi.begin(name.c_str(), password.c_str());
  }
  String host = accessPoint;
  host.toLowerCase(); // emboite-xxxx.local
  if (MDNS.begin(host.c_str())) {
    MDNS.addService("emboite", "tcp", kTcpPort);
  }
  server.begin();
  server.setNoDelay(true);
}

bool isRefused(const IPAddress& address) {
  for (int i = 0; i < kRefusedAddresses; ++i) {
    if (refusedUsed[i] && refusedAddress[i] == address) {
      if ((long)(millis() - refusedUntil[i]) < 0) {
        return true;
      }
      refusedUsed[i] = false;
    }
  }
  return false;
}

void refuseAddress(const IPAddress& address) {
  int slot = -1;
  for (int i = 0; i < kRefusedAddresses; ++i) {
    if (refusedUsed[i] && refusedAddress[i] == address) {
      slot = i;
    }
  }
  if (slot < 0) {
    slot = nextRefusedSlot;
    nextRefusedSlot = (nextRefusedSlot + 1) % kRefusedAddresses;
  }
  refusedUsed[slot] = true;
  refusedAddress[slot] = address;
  refusedUntil[slot] = millis() + kRefuseTime;
}

// One computer at a time: a new connection replaces the computer in use once it gives the
// board's password (answerCandidate).
void serveNetwork() {
  if (server.hasClient()) {
#if defined(ARDUINO_ARCH_ESP8266)
    WiFiClient incoming = server.available(); // the new connection
#else
    WiFiClient incoming = server.accept();
#endif
    if (isRefused(incoming.remoteIP())) {
      incoming.stop(); // this computer just gave a wrong password: no guessing at full speed
    } else {
      if (candidateConnected) {
        candidate.stop(); // the newest one waits for its password
      }
      candidate = incoming;
      candidate.setNoDelay(true);
      waiting.length = 0;
      waiting.tooLong = false;
      candidateConnected = true;
      candidateSince = millis();
      candidate.println(kHello);
    }
  }
  if (candidateConnected && (!candidate.connected() || millis() - candidateSince > kCandidateTime)) {
    candidate.stop();
    candidateConnected = false;
  }
  if (clientConnected && !client.connected()) {
    clientConnected = false;
    resetAll(); // the computer went away: nothing keeps running on its own
  }
}

// A line of the waiting connection: "?" and "Z <password>" only. The right password makes it the
// computer in use (the previous one is let go); a wrong one closes it.
void answerCandidate(const char* text) {
  if (text[0] == 'Z' && (text[1] == ' ' || text[1] == '\0')) {
    if (strcmp(text[1] == ' ' ? text + 2 : "", boardPassword) == 0) {
      if (clientConnected) {
        client.stop();
      }
      client = candidate;
      candidate = WiFiClient();
      candidateConnected = false;
      network.length = 0;
      network.tooLong = false;
      clientConnected = true;
      client.println("ok");
    } else {
      const IPAddress from = candidate.remoteIP();
      candidate.println("! password");
      candidate.stop();
      candidateConnected = false;
      refuseAddress(from);
    }
  } else if (strcmp(text, "?") == 0) {
    candidate.println(kHello);
  } else {
    candidate.println("! locked");
  }
}
#endif

#if defined(EMB_BLUETOOTH)
// Bluetooth serial device with the name of the Wi-Fi network (Wi-Fi must start first).
// Pairing without a code ("just works"): nothing to type on the computer or the phone.
void startBluetooth() {
  bluetoothPort.enableSSP(false, false);
  bluetoothPort.begin(accessPoint);
}

// No greeting: a phone would show it. A computer asks "?" first.
void serveBluetooth() {
  const bool connected = bluetoothPort.hasClient();
  if (connected && !bluetoothConnected) {
    bluetooth.length = 0;
  bluetooth.tooLong = false;
    bluetoothComputer = false;
    bluetoothUnlocked = false;
  } else if (!connected && bluetoothConnected) {
    if (bluetoothComputer) {
      resetAll(); // the computer went away: nothing keeps running on its own
    }
    bluetoothComputer = false;
    bluetoothUnlocked = false;
  }
  bluetoothConnected = connected;
}
#endif

#if defined(EMB_MODULE)
const int kModuleSaved = 0x4A; // first EEPROM byte when the settings were written by this firmware

bool moduleBaudOk(long baud) {
  return baud == 9600 || baud == 19200 || baud == 38400 || baud == 57600 || baud == 115200;
}

// Pins 0 and 1 are the USB link.
bool modulePinsOk(long rx, long tx, long baud) {
  return rx > 1 && tx > 1 && rx != tx && rx < NUM_DIGITAL_PINS && tx < NUM_DIGITAL_PINS && rx < kMaxPins &&
         tx < kMaxPins && moduleBaudOk(baud);
}

// Starts the link with the module; false when these pins cannot be used.
bool startModule(long rx, long tx, long baud) {
  if (!modulePinsOk(rx, tx, baud)) {
    return false;
  }
  if (modulePort != nullptr) { // moves: the previous link stops
    if (moduleSoftware) {
      delete (SoftwareSerial*)modulePort;
    } else {
      ((HardwareSerial*)modulePort)->end();
    }
    modulePort = nullptr;
    module.stream = nullptr;
  }
  moduleSoftware = false;
  moduleComputer = false;
#if defined(HAVE_HWSERIAL1)
  // The Mega's own serial ports, when the module is on them.
  HardwareSerial* hardware = nullptr;
  if (rx == 19 && tx == 18) {
    hardware = &Serial1;
  }
#if defined(HAVE_HWSERIAL2)
  if (rx == 17 && tx == 16) {
    hardware = &Serial2;
  }
#endif
#if defined(HAVE_HWSERIAL3)
  if (rx == 15 && tx == 14) {
    hardware = &Serial3;
  }
#endif
  if (hardware != nullptr) {
    hardware->begin(baud);
    modulePort = hardware;
  }
#endif
  if (modulePort == nullptr) {
    if (digitalPinToPCICR((uint8_t)rx) == nullptr) {
      return false; // SoftwareSerial needs a pin with a "pin change" interrupt to receive
    }
    SoftwareSerial* software = new SoftwareSerial(rx, tx);
    software->begin(baud);
    software->listen();
    modulePort = software;
    moduleSoftware = true;
  }
  module.stream = modulePort;
  module.length = 0;
  module.tooLong = false;
  output[rx] = false;
  output[tx] = false;
  moduleRx = rx;
  moduleTx = tx;
  moduleBaud = baud;
  return true;
}

// Settings kept in the EEPROM: marker, rx, tx, baud / 100 (two bytes).
void saveModule(long rx, long tx, long baud) {
  EEPROM.update(0, rx < 0 ? 0xFF : kModuleSaved);
  EEPROM.update(1, (byte)rx);
  EEPROM.update(2, (byte)tx);
  EEPROM.update(3, (byte)((baud / 100) >> 8));
  EEPROM.update(4, (byte)((baud / 100) & 0xFF));
}

void loadModule() {
  if (EEPROM.read(0) == kModuleSaved) {
    startModule(EEPROM.read(1), EEPROM.read(2), ((long)EEPROM.read(3) << 8 | EEPROM.read(4)) * 100L);
  }
}

// "J <rx> <tx> <baud>": saved and started; "J" alone forgets it (the link stops at the next start).
bool setupModule(const char* command, int position) {
  long rx = 0;
  long tx = 0;
  long baud = 0;
  if (!readNumber(command, &position, &rx)) {
    saveModule(-1, -1, 0);
    return true;
  }
  if (!readNumber(command, &position, &tx) || !readNumber(command, &position, &baud)) {
    return false;
  }
  if (!modulePinsOk(rx, tx, baud)) {
    return false;
  }
  saveModule(rx, tx, baud);
  if (rx != moduleRx || tx != moduleTx || baud != moduleBaud) {
    if (out == modulePort) {
      return true; // the computer talks through it: the new pins are used from the next start
    }
    return startModule(rx, tx, baud);
  }
  return true;
}
#endif

// Every output LOW, no sound, servos released, strip, matrix and screens cleared.
void resetAll() {
  stopTone();
  if (stripPin >= 0) {
    strip.clear();
    strip.show();
  }
  if (matrixPins[0] >= 0) {
    for (int i = 1; i <= 8; i++) {
      matrixSend(i, 0);
    }
  }
  if (lcd != nullptr) {
    lcd->clear();
  }
  if (lcd16 != nullptr) {
    lcd16->clear();
  }
  if (oled != nullptr) {
    oled->clear();
  }
  for (int i = 0; i < kMaxServos; i++) {
    if (servoPins[i] >= 0) {
      releaseServo(servoPins[i]);
    }
  }
  for (int i = 0; i < kMaxPins && i < NUM_DIGITAL_PINS; i++) {
    if (output[i]) {
      digitalWrite(i, LOW);
    }
  }
}

void execute(const char* command) {
  int position = 1;
  long pin = 0;
  long value = 0;
  switch (command[0]) {
  case '?':
    reply(kHello);
    return;
#if defined(EMB_WIFI)
  case 'W':
  case 'V':
    // Over USB only: nobody nearby can move the board to another network or change its password.
    // A refusal never echoes the command: it holds a password.
    if (out != &Serial) {
      reply("! usb");
    } else if (command[0] == 'W') {
      joinNetwork(textAfter(command, position));
      reply("ok");
    } else {
      reply(setBoardPassword(textAfter(command, position)) ? "ok" : "! V");
    }
    return;
  case 'I':
    networkState();
    return;
#endif
#if defined(EMB_MODULE)
  case 'J':
    if (setupModule(command, position)) {
      reply("ok");
      return;
    }
    break;
  case 'K':
    if (moduleRx < 0) {
      reply("k -");
    } else {
      out->print("k ");
      out->print(moduleRx);
      out->print(' ');
      out->print(moduleTx);
      out->print(' ');
      out->println(moduleBaud);
    }
    return;
#endif
#if defined(EMB_BLUETOOTH) || defined(EMB_MODULE)
  case 'B':
    out->print('b');
    if (phoneMessage[0] != '\0') {
      out->print(' ');
      out->print(phoneMessage);
      phoneMessage[0] = '\0';
    }
    out->println();
    return;
  case 'Y':
#if defined(EMB_BLUETOOTH)
    if (bluetoothConnected && !bluetoothComputer) {
      bluetoothPort.println(textAfter(command, position));
    }
#else
    if (modulePort != nullptr && !moduleComputer) {
      modulePort->println(textAfter(command, position));
    }
#endif
    reply("ok");
    return;
#endif
  case 'X':
    resetAll();
    reply("ok");
    return;
  case 'M':
    if (readNumber(command, &position, &pin) && validPin(pin)) {
      while (command[position] == ' ') {
        position++;
      }
      const char mode = command[position];
      if (mode == 'O' || mode == 'I' || mode == 'U') {
        releaseServo(pin);
        if (pin == tonePin) {
          stopTone();
        }
        pinMode(pin, mode == 'O' ? OUTPUT : (mode == 'U' ? INPUT_PULLUP : INPUT));
        output[pin] = mode == 'O';
        reply("ok");
        return;
      }
    }
    break;
  case 'D':
    if (readNumber(command, &position, &pin) && validPin(pin) && readNumber(command, &position, &value)) {
      digitalWrite(pin, value != 0 ? HIGH : LOW);
      reply("ok");
      return;
    }
    break;
  case 'F': {
    long dio = 0;
    if (readNumber(command, &position, &pin) && validPin(pin) && readNumber(command, &position, &dio) && validPin(dio)) {
      releaseServo(pin);
      releaseServo(dio);
      output[pin] = false;
      output[dio] = false;
      const bool show = readNumber(command, &position, &value);
      emb_tm_show(pin, dio, show, value);
      reply("ok");
      return;
    }
    break;
  }
  case 'Q': {
    int pins[4];
    long number = 0;
    long steps = 0;
    bool valid = true;
    for (int i = 0; i < 4 && valid; i++) {
      valid = readNumber(command, &position, &number) && validPin(number);
      pins[i] = (int)number;
    }
    if (valid && readNumber(command, &position, &steps) && readNumber(command, &position, &value)) {
      stepMotor(pins, steps, value);
      reply("ok");
      return;
    }
    break;
  }
  case 'P':
    if (readNumber(command, &position, &pin) && validPin(pin) && readNumber(command, &position, &value)) {
      analogWrite(pin, constrain(value, 0, 255));
      reply("ok");
      return;
    }
    break;
  case 'T': {
    long duration = 0;
    if (readNumber(command, &position, &pin) && validPin(pin) && readNumber(command, &position, &value) &&
        readNumber(command, &position, &duration)) {
      if (tonePin >= 0 && tonePin != pin) {
        stopTone(); // one sound at a time
      }
      if (value <= 0) {
        if (tonePin == pin) {
          stopTone();
        } else {
          noTone(pin);
        }
      } else {
        releaseServo(pin);
        output[pin] = true;
        tonePin = pin;
        toneEnd = duration > 0 ? max(millis() + (unsigned long)duration, 1UL) : 0;
        if (duration > 0) {
          tone(pin, (unsigned int)constrain(value, 31L, 65535L), (unsigned long)duration);
        } else {
          tone(pin, (unsigned int)constrain(value, 31L, 65535L));
        }
      }
      reply("ok");
      return;
    }
    break;
  }
  case 'S':
    if (readNumber(command, &position, &pin) && validPin(pin) && readNumber(command, &position, &value) &&
        writeServo(pin, constrain(value, 0, 180))) {
      reply("ok");
      return;
    }
    break;
  case 'U': {
    long echo = 0;
    if (readNumber(command, &position, &pin) && validPin(pin) && readNumber(command, &position, &echo) &&
        validPin(echo)) {
      reply('u', pin, distanceMillimetres(pin, echo));
      return;
    }
    break;
  }
  case 'H':
    if (readNumber(command, &position, &pin) && validPin(pin) && readNumber(command, &position, &value)) {
      readDht(pin, value);
      return;
    }
    break;
  case 'L':
  case 'O':
    if (readNumber(command, &position, &value)) {
      if (command[0] == 'L') {
        showOnLcd(value, textAfter(command, position));
      } else {
        showOnOled(value, textAfter(command, position));
      }
      reply("ok");
      return;
    }
    break;
  case 'C': {
    long wiring[6];
    bool ok = true;
    for (int i = 0; ok && i < 6; i++) {
      ok = readNumber(command, &position, &wiring[i]) && validPin(wiring[i]);
    }
    if (ok && readNumber(command, &position, &value)) {
      showOnLcd16(wiring, value, textAfter(command, position));
      reply("ok");
      return;
    }
    break;
  }
  case 'N': {
    long numbers[5];
    bool ok = readNumber(command, &position, &pin) && validPin(pin);
    for (int i = 0; ok && i < 5; i++) {
      ok = readNumber(command, &position, &numbers[i]);
    }
    if (ok && numbers[0] >= 1 && numbers[0] <= 300) {
      setPixels(pin, numbers[0], numbers[1], constrain(numbers[2], 0, 255), constrain(numbers[3], 0, 255),
                constrain(numbers[4], 0, 255));
      reply("ok");
      return;
    }
    break;
  }
  case 'G': {
    long numbers[4];
    bool ok = readNumber(command, &position, &pin) && validPin(pin);
    for (int i = 0; ok && i < 4; i++) {
      ok = readNumber(command, &position, &numbers[i]);
    }
    if (ok && validPin(numbers[0]) && validPin(numbers[1]) && numbers[2] >= 1 && numbers[2] <= 8) {
      matrixRow(pin, numbers[0], numbers[1], numbers[2], numbers[3] & 0xFF);
      reply("ok");
      return;
    }
    break;
  }
  case 'R':
    if (readNumber(command, &position, &pin) && validPin(pin)) {
      reply('r', pin, digitalRead(pin) == HIGH ? 1 : 0);
      return;
    }
    break;
  case 'A':
    if (readNumber(command, &position, &pin) && validPin(pin)) {
      reply('a', pin, analogRead(pin));
      return;
    }
    break;
  }
  out->print("! ");
  out->println(command);
}

void setup() {
  Serial.begin(kBaud);
#if defined(ARDUINO_ARCH_ESP32)
  analogReadResolution(10); // 0-1023, as on the Arduino boards
#endif
  for (int i = 0; i < kMaxPins; i++) {
    output[i] = false;
  }
  for (int i = 0; i < kMaxServos; i++) {
    servoPins[i] = -1;
  }
#if defined(EMB_WIFI)
  startWifi();
#endif
#if defined(EMB_BLUETOOTH)
  startBluetooth();
#endif
#if defined(EMB_MODULE)
  loadModule();
#endif
  reply(kHello);
}

// Executes the complete lines received on `input`; the answers go back to it.
#if defined(EMB_BLUETOOTH)
// A line of the computer connected over Bluetooth (after its "?"): "Z <password>" unlocks the
// commands, as over Wi-Fi (audit #175). False when the line is answered here.
bool bluetoothAccepted(const char* text) {
  if (text[0] == 'Z' && (text[1] == ' ' || text[1] == '\0')) {
    if (bluetoothRefusing) {
      if ((long)(millis() - bluetoothRefuseUntil) < 0) {
        reply("! password"); // wrong passwords were just given: no guessing at full speed
        return false;
      }
      bluetoothRefusing = false;
    }
    bluetoothUnlocked = strcmp(text[1] == ' ' ? text + 2 : "", boardPassword) == 0;
    if (bluetoothUnlocked) {
      bluetoothFailures = 0;
    } else {
      // 3 s, then twice as long after each wrong password, 30 s at most.
      unsigned long wait = kRefuseTime;
      for (int i = 0; i < bluetoothFailures && wait < kBluetoothRefuseMax; ++i) {
        wait *= 2;
      }
      bluetoothRefuseUntil = millis() + (wait < kBluetoothRefuseMax ? wait : kBluetoothRefuseMax);
      bluetoothRefusing = true;
      if (bluetoothFailures < 8) {
        ++bluetoothFailures;
      }
    }
    reply(bluetoothUnlocked ? "ok" : "! password");
    return false;
  }
  if (!bluetoothUnlocked && strcmp(text, "?") != 0) {
    reply("! locked");
    return false;
  }
  return true;
}
#endif


void readFrom(Input& input) {
  while (input.stream->available() > 0) {
    const char c = input.stream->read();
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      input.text[input.length] = '\0';
#if defined(EMB_BLUETOOTH)
      if (&input == &bluetooth && !bluetoothComputer) {
        if (strcmp(input.text, "?") == 0) {
          bluetoothComputer = true; // the Live mode of a computer
        } else {
          if (input.length > 0) {
            strcpy(phoneMessage, input.text); // a phone: kept for the "B" command (cut when too long)
          }
          input.length = 0;
          input.tooLong = false;
          continue;
        }
      }
#endif
#if defined(EMB_MODULE)
      if (&input == &module && !moduleComputer) {
        if (strcmp(input.text, "?") == 0) {
          moduleComputer = true; // the Live mode of a computer
        } else {
          if (input.length > 0) {
            strcpy(phoneMessage, input.text); // a phone: kept for the "B" command (cut when too long)
          }
          input.length = 0;
          input.tooLong = false;
          continue;
        }
      }
#endif
      // A text for the phone ("Y") may be cut (a known limit on AVR boards); any other command is
      // refused rather than run with a part missing (a Wi-Fi password saved cut, audit #184).
      if (input.tooLong && input.text[0] != 'Y') {
        input.stream->println("! too long");
      } else if (input.length > 0) {
        out = input.stream;
#if defined(EMB_WIFI)
        if (&input == &waiting) {
          answerCandidate(input.text);
          out = &Serial;
          input.length = 0;
          input.tooLong = false;
          continue;
        }
#endif
#if defined(EMB_BLUETOOTH)
        if (&input == &bluetooth && !bluetoothAccepted(input.text)) {
          out = &Serial;
          input.length = 0;
          input.tooLong = false;
          continue;
        }
#endif
        execute(input.text);
        out = &Serial;
      }
      input.length = 0;
      input.tooLong = false;
    } else if (input.length < kMaxLine) {
      input.text[input.length++] = c;
    } else {
      input.tooLong = true;
    }
  }
}

void loop() {
  if (tonePin >= 0 && toneEnd != 0 && (long)(millis() - toneEnd) >= 0) {
    stopTone();
  }
  readFrom(usb);
#if defined(EMB_WIFI)
  serveNetwork();
  if (candidateConnected) {
    readFrom(waiting);
  }
  if (clientConnected) {
    readFrom(network);
  }
#endif
#if defined(ARDUINO_ARCH_ESP8266)
  MDNS.update();
#endif
#if defined(EMB_BLUETOOTH)
  serveBluetooth();
  if (bluetoothConnected) {
    readFrom(bluetooth);
  }
#endif
#if defined(EMB_MODULE)
  if (modulePort != nullptr) {
    readFrom(module);
  }
#endif
}
