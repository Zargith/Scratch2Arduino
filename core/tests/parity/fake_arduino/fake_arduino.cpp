// The fake Arduino core of the parity test: see Arduino.h. Usage: <sketch> <milliseconds>.
#include "Arduino.h"

#include "../parity_inputs.hpp"
#include "Servo.h"

#include <cstdio>
#include <iomanip>
#include <map>
#include <sstream>

namespace {

long long clockUs = 0;
long long limitUs = 0;
std::map<std::string, std::string> last; ///< Last value printed per channel: only changes are printed.

long long nowMs() {
    return clockUs / 1000;
}

void emit(long long ms, const std::string& channel, const std::string& value, bool always = false) {
    if (!always) {
        auto& previous = last[channel];
        if (previous == value) {
            return;
        }
        previous = value;
    }
    std::printf("%lld %s %s\n", ms, channel.c_str(), value.c_str());
}

/// Moves the clock; the program ends once the time asked for has passed (a sketch never returns).
void advance(long long us) {
    clockUs += us;
    if (clockUs > limitUs) {
        std::fflush(stdout);
        std::exit(0);
    }
}

std::string lineBuffer;

} // namespace

FakeSerial Serial;

String::String(double value, int decimals) {
    std::ostringstream text;
    text << std::fixed << std::setprecision(decimals) << value;
    assign(text.str());
}

void FakeSerial::print(const String& text) {
    lineBuffer += text;
}

void FakeSerial::println(const String& text) {
    emit(nowMs(), "serial", lineBuffer + text, true);
    lineBuffer.clear();
}

void Servo::write(int angle) {
    if (pin_ >= 0) {
        emit(nowMs(), "servo" + std::to_string(pin_), std::to_string(constrain(angle, 0, 180)));
    }
}

void pinMode(int /*pin*/, int /*mode*/) {}

void digitalWrite(int pin, int value) {
    emit(nowMs(), "pin" + std::to_string(pin), value == LOW ? "0" : "255");
}

// A read takes a microsecond: enough for a "wait until" loop to see the time pass, too little to
// drift from the Live interpreter, whose reads take no time.
constexpr long long kReadUs = 1;

int digitalRead(int pin) {
    advance(kReadUs);
    return emboite::parity::digitalInput(pin, nowMs()) ? HIGH : LOW;
}

void analogWrite(int pin, int value) {
    emit(nowMs(), "pin" + std::to_string(pin), std::to_string(constrain(value, 0, 255)));
}

int analogRead(int pin) {
    advance(kReadUs);
    return emboite::parity::analogInput(pin, nowMs());
}

void delay(unsigned long ms) {
    advance(static_cast<long long>(ms) * 1000);
}

void delayMicroseconds(unsigned int us) {
    advance(us);
}

unsigned long millis() {
    return static_cast<unsigned long>(nowMs());
}

unsigned long micros() {
    return static_cast<unsigned long>(clockUs);
}

// The echo is read at once: in Live the firmware measures it, which the interpreter does not wait for.
unsigned long pulseIn(int /*pin*/, int /*state*/, unsigned long /*timeout*/) {
    advance(kReadUs);
    return static_cast<unsigned long>(emboite::parity::distanceInput(nowMs())) * 58UL;
}

void tone(int pin, unsigned int frequency, unsigned long duration) {
    emit(nowMs(), "tone" + std::to_string(pin), std::to_string(frequency));
    if (duration > 0) {
        emit(nowMs() + static_cast<long long>(duration), "tone" + std::to_string(pin), "0");
    }
}

void noTone(int pin) {
    emit(nowMs(), "tone" + std::to_string(pin), "0");
}

long random(long high) {
    return random(0, high);
}

long random(long low, long high) {
    return high > low ? low + std::rand() % (high - low) : low; // NOLINT(cert-msc30-c,cert-msc50-cpp)
}

void randomSeed(unsigned long seed) {
    std::srand(static_cast<unsigned int>(seed));
}

long map(long value, long fromLow, long fromHigh, long toLow, long toHigh) {
    return fromHigh == fromLow ? toLow : (value - fromLow) * (toHigh - toLow) / (fromHigh - fromLow) + toLow;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s <milliseconds>\n", argv[0]);
        return 2;
    }
    char* end = nullptr;
    const long long ms = std::strtoll(argv[1], &end, 10);
    if (end == argv[1] || *end != '\0' || ms <= 0 || ms > 24LL * 3600 * 1000) {
        std::fprintf(stderr, "%s: not a number of milliseconds\n", argv[1]);
        return 2;
    }
    limitUs = ms * 1000;
    setup();
    for (;;) {
        loop();
        advance(1000); // one turn of loop() per millisecond, as the Live interpreter steps
    }
}
