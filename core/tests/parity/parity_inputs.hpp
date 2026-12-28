#pragma once

// Inputs seen by both sides of the parity test (test_parity.cpp): the Live interpreter and the
// generated sketch built with the fake Arduino core. Functions of the time only, so both read
// the same values at the same moment.

namespace emboite::parity {

/// Level of a digital input pin at `ms`: changes every 700 ms, pins out of step.
inline bool digitalInput(int pin, long long ms) {
    return ((ms / 700) + pin) % 2 == 1;
}

/// Value of an analog input pin at `ms` (0 to 1023): steps of 250 ms, pins shifted. Steps, not a
/// ramp: the two sides read at about the same time, not at the same microsecond.
inline int analogInput(int pin, long long ms) {
    return static_cast<int>((((ms + 125) / 250) * 97 + static_cast<long long>(pin) * 100) % 1024);
}

/// Distance seen by an ultrasonic sensor at `ms` (cm): near (10) then far (50), 1.5 s each.
inline int distanceInput(long long ms) {
    return ((ms + 125) / 1500) % 2 == 0 ? 10 : 50;
}

} // namespace emboite::parity
