/*
 * frank-dev — the Arduino that uLisp (third_party/ulisp) thinks it runs on:
 * Serial is the screen and the keys, the pins are the expansion header's,
 * SD is the card, tft is fk's graphics (320x240, 16 bits). arduino.cpp has
 * the code; no object has a constructor (a program's are never run).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fk.h>

typedef bool boolean;
typedef uint8_t byte;
#define PSTR(s) (s)
#define F(s) (s)
#define PROGMEM
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define INPUT_PULLDOWN 3
#define bitRead(v, b) (((v) >> (b)) & 1)
#define bitSet(v, b) ((v) |= (1UL << (b)))
#define bitClear(v, b) ((v) &= ~(1UL << (b)))
#define bitWrite(v, b, x) ((x) ? bitSet(v, b) : bitClear(v, b))
typedef uint8_t BitOrder;
#define LSBFIRST 0
#define MSBFIRST 1
#define LED_BUILTIN 25
#define SDCARD_SS_PIN 0
/* the RP2350's SIO registers (uLisp's :gpio-in... for register) */
#define SIO_BASE 0xd0000000u
#define SIO_GPIO_IN_OFFSET 0x004
#define SIO_GPIO_OUT_OFFSET 0x010
#define SIO_GPIO_OUT_SET_OFFSET 0x018
#define SIO_GPIO_OUT_CLR_OFFSET 0x020
#define SIO_GPIO_OUT_XOR_OFFSET 0x028
#define SIO_GPIO_OE_OFFSET 0x030
#define SIO_GPIO_OE_SET_OFFSET 0x038
#define SIO_GPIO_OE_CLR_OFFSET 0x040
#define SIO_GPIO_OE_XOR_OFFSET 0x048
typedef int eAnalogReference;
static inline void analogReference(eAnalogReference r) { (void)r; }
#define FRANK_WORKSPACE 250000          /* objects, 8 bytes each: 2 MB of PSRAM */

extern uint32_t frank_stack_low;        /* the stack's bottom (MSPLIM and a margin) */

unsigned long millis(void);
unsigned long micros(void);
void delay(unsigned long ms);
void delayMicroseconds(unsigned int us);
void yield(void);
void pinMode(int pin, int mode);
void digitalWrite(int pin, int v);
int digitalRead(int pin);
int analogRead(int pin);
void analogWrite(int pin, int v);
void analogReadResolution(int bits);
void analogWriteResolution(int bits);
void tone(int pin, unsigned int hz, unsigned long ms = 0);
void noTone(int pin);
long random(long max);
long random(long min, long max);
void randomSeed(unsigned long seed);
int digitalPinToInterrupt(int pin);
void shiftOut(int data, int clock, int order, uint8_t v);
uint8_t shiftIn(int data, int clock, int order);

/* the console */
struct SerialFrank {
    void begin(long baud) { (void)baud; }
    void end() {}
    void flush();
    explicit operator bool() const { return true; }
    int available();
    int read();
    int peek();
    size_t write(uint8_t c);
    size_t print(const char *s);
    size_t print(long n);
    size_t println(const char *s = "");
    void setTimeout(long ms) { (void)ms; }
};
extern SerialFrank Serial, Serial1;
typedef SerialFrank Stream;
typedef SerialFrank Print;

/* the card, as the SD library has it (with-sd-card, save-image, directory) */
#define O_READ 1
#define O_RDWR 2
#define O_CREAT 4
#define O_APPEND 8
#define O_TRUNC 16
#define FILE_READ O_READ
#define FILE_WRITE (O_RDWR | O_CREAT | O_APPEND)
struct File {
    FILE *f;
    void *dir;
    char nm[64];
    int read();
    size_t write(uint8_t c);
    size_t write(const uint8_t *b, size_t n);
    int available();
    int peek();
    void close();
    unsigned long size();
    bool seek(unsigned long pos);
    unsigned long position();
    const char *name() { return nm; }
    bool isDirectory() { return dir != NULL; }
    File openNextFile();
    explicit operator bool() const { return f != NULL || dir != NULL; }
};
struct SDFrank {
    bool begin(int cs = 0) { (void)cs; return true; }
    template <typename T> bool begin(int cs, T &spi) { (void)cs, (void)spi; return true; }
    void end() {}
    File open(const char *path, int mode = O_READ);
    bool exists(const char *path);
    bool remove(const char *path);
    bool mkdir(const char *path);
    bool rmdir(const char *path);
};
extern SDFrank SD;

/* graphics: Adafruit GFX's calls (with RGB565 colours) on fk's 320x240 picture */
struct GfxFrank {
    bool begin() { return true; }
    void init(int w = 0, int h = 0) { (void)w, (void)h; }
    int16_t width();
    int16_t height();
    void drawPixel(int16_t x, int16_t y, uint16_t c);
    uint16_t readPixel(int16_t x, int16_t y);
    void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t c);
    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c);
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c);
    void fillScreen(uint16_t c);
    void drawCircle(int16_t x, int16_t y, int16_t r, uint16_t c);
    void fillCircle(int16_t x, int16_t y, int16_t r, uint16_t c);
    void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t c);
    void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r, uint16_t c);
    void drawTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t c);
    void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t c);
    void drawChar(int16_t x, int16_t y, unsigned char ch, uint16_t c, uint16_t bg, uint8_t size);
    void setCursor(int16_t x, int16_t y);
    void setTextColor(uint16_t c);
    void setTextColor(uint16_t c, uint16_t bg);
    void setTextSize(uint8_t s);
    void setTextWrap(bool w);
    void setRotation(uint8_t r) { (void)r; }
    void invertDisplay(bool i) { (void)i; }
    size_t write(uint8_t c);
    void startWrite() {}
    void endWrite() {}
};
extern GfxFrank tft;
/* the picture opened by the first drawing; the prompt closes it after a key */
void frank_gfx_done(void);
