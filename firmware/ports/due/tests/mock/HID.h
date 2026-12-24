// Mock minimo de la libreria HID del core arduino:sam (make -C tests mock).
#ifndef MOCK_HID_H
#define MOCK_HID_H

#include <Arduino.h>
#include <stdint.h>
#include "USB/PluggableUSB.h"

struct HIDSubDescriptor {
  HIDSubDescriptor *next = nullptr;
  HIDSubDescriptor(const void *d, const uint16_t l) : data(d), length(l) {}
  const void *data;
  const uint16_t length;
};

class HID_ : public PluggableUSBModule {
public:
  HID_() : PluggableUSBModule(1, 1, epType) {}
  int begin() { return 0; }
  int SendReport(uint8_t id, const void *data, int len);
  void AppendDescriptor(HIDSubDescriptor *node);

protected:
  bool setup(USBSetup &) override { return false; }
  int getInterface(uint8_t *) override { return 0; }
  int getDescriptor(USBSetup &) override { return 0; }
  uint32_t epType[1] = {EP_TYPE_INTERRUPT_IN};
};

HID_ &HID();

#endif // MOCK_HID_H
