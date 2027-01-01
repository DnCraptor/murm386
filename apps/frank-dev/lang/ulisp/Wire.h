/* frank-dev — Arduino's Wire (I2C) for uLisp: fk's I2C on the expansion header (arduino.cpp)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "Arduino.h"
struct TwoWire {
    uint8_t addr, n, pos, len;
    uint8_t buf[64];
    void begin();
    void end();
    void setClock(unsigned long hz);
    void beginTransmission(uint8_t a);
    size_t write(uint8_t c);
    uint8_t endTransmission(bool stop = true);
    uint8_t requestFrom(uint8_t a, uint8_t count, bool stop = true);
    int read();
    int available();
};
extern TwoWire Wire;
