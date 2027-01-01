/* frank-dev — Arduino's SPI for uLisp: fk's SPI on the expansion header (arduino.cpp)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "Arduino.h"
#define SPI_MODE0 0
#define SPI_MODE1 1
#define SPI_MODE2 2
#define SPI_MODE3 3
struct SPISettings {
    unsigned long clock;
    int order, mode;
    SPISettings(unsigned long c, int o, int m) : clock(c), order(o), mode(m) {}
};
struct SPIClass {
    void begin() {}
    void end();
    void beginTransaction(SPISettings s);
    void endTransaction();
    uint8_t transfer(uint8_t b);
};
extern SPIClass SPI;
