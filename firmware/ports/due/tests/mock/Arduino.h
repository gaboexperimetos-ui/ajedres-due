// Mock minimo de Arduino.h para compilar y tipar el firmware en el PC
// (make -C tests mock). No es el core real: solo reproduce las firmas que
// usan chess.ino, kbd.cpp y msc.cpp, para que un error de sintaxis o de tipos
// se vea sin placa y sin arduino-cli.
#ifndef MOCK_ARDUINO_H
#define MOCK_ARDUINO_H

#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#define LED_BUILTIN 13
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0

inline unsigned long millis() { return 0UL; }
inline unsigned long micros() { return 0UL; }
inline void delay(unsigned long) {}
inline void pinMode(uint8_t, uint8_t) {}
inline void digitalWrite(uint8_t, uint8_t) {}

class Stream {
public:
  virtual ~Stream() {}
  virtual int available() { return 0; }
  virtual int read() { return -1; }
  virtual size_t write(uint8_t) { return 1; }
  size_t print(const char *s) { return s ? strlen(s) : 0; }
  size_t print(int v) { return (size_t)(v >= 0 ? v : -v); }
  size_t println(const char *s = "") { return print(s) + 1; }
  size_t println(int v) { return print(v) + 1; }
};

class SerialMock : public Stream {
public:
  void begin(unsigned long) {}
  explicit operator bool() const { return true; }
};

extern uint8_t g_mockFifo[3][64];
extern SerialMock SerialUSB;
extern SerialMock Serial;

#endif // MOCK_ARDUINO_H
