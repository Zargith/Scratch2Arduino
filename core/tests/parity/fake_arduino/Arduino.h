#pragma once

// A fake Arduino core, enough for the generated sketches of the parity test (test_parity.cpp):
// a virtual clock, inputs from parity_inputs.hpp, and every output change printed on stdout as
// "<ms> <channel> <value>" (channels: pin<N>, tone<N>, servo<N>, serial).

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <type_traits>

using byte = std::uint8_t;
using boolean = bool;

constexpr int LOW = 0;
constexpr int HIGH = 1;
constexpr int INPUT = 0;
constexpr int OUTPUT = 1;
constexpr int INPUT_PULLUP = 2;
constexpr int LED_BUILTIN = 13; // the examples are for the Uno
constexpr int A0 = 14;
constexpr int A1 = 15;
constexpr int A2 = 16;
constexpr int A3 = 17;
constexpr int A4 = 18;
constexpr int A5 = 19;

void pinMode(int pin, int mode);
void digitalWrite(int pin, int value);
int digitalRead(int pin);
void analogWrite(int pin, int value);
int analogRead(int pin);
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
unsigned long millis();
unsigned long micros();
unsigned long pulseIn(int pin, int state, unsigned long timeout = 1000000UL);
void tone(int pin, unsigned int frequency, unsigned long duration = 0);
void noTone(int pin);
long random(long high);
long random(long low, long high);
void randomSeed(unsigned long seed);

// By value: decltype(a < b ? a : b) would be a reference to a parameter, dangling once returned.
template <typename A, typename B> std::common_type_t<A, B> min(A a, B b) { return a < b ? a : b; }
template <typename A, typename B> std::common_type_t<A, B> max(A a, B b) { return a > b ? a : b; }
template <typename T, typename L, typename H> T constrain(T value, L low, H high) {
    return value < low ? static_cast<T>(low) : (value > high ? static_cast<T>(high) : value);
}
long map(long value, long fromLow, long fromHigh, long toLow, long toHigh);

class String : public std::string {
public:
    String() = default;
    String(const char* text) : std::string(text) {}               // NOLINT(google-explicit-constructor)
    String(const std::string& text) : std::string(text) {}        // NOLINT(google-explicit-constructor)
    String(long value) : std::string(std::to_string(value)) {}    // NOLINT(google-explicit-constructor)
    String(int value) : std::string(std::to_string(value)) {}     // NOLINT(google-explicit-constructor)
    String(double value, int decimals = 2);                        // NOLINT(google-explicit-constructor)
};

class FakeSerial {
public:
    void begin(long /*baud*/) {}
    void print(const String& text);
    void print(long value) { print(String(value)); }
    void print(double value, int decimals = 2) { print(String(value, decimals)); }
    void println(const String& text);
    void println(long value) { println(String(value)); }
    void println(int value) { println(String(value)); }
    void println(double value, int decimals = 2) { println(String(value, decimals)); }
    void println() { println(String()); }
};

extern FakeSerial Serial;

void setup();
void loop();
