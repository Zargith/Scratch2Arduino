#pragma once

#include "Arduino.h"

class Servo {
public:
    void attach(int pin) { pin_ = pin; }
    void detach() { pin_ = -1; }
    [[nodiscard]] bool attached() const { return pin_ >= 0; }
    void write(int angle);

private:
    int pin_ = -1;
};
