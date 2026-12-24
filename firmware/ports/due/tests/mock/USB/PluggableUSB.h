// Mock minimo de USB/PluggableUSB.h + USBCore.h del core arduino:sam. Solo
// para compilar y tipar el firmware en el PC (make -C tests mock).
#ifndef MOCK_PLUGGABLE_USB_H
#define MOCK_PLUGGABLE_USB_H

#include <Arduino.h>
#include <stdint.h>

#define USB_DEVICE_CLASS_HUMAN_INTERFACE 0x03
#define USB_DEVICE_CLASS_STORAGE 0x08
#define MSC_SUBCLASS_SCSI 0x06
#define MSC_PROTOCOL_BULK_ONLY 0x50
#define MSC_RESET 0xFF
#define MSC_GET_MAX_LUN 0xFE
#define GET_DESCRIPTOR 0x06
#define USB_STRING_DESCRIPTOR_TYPE 0x03
#define USB_CONFIGURATION_DESCRIPTOR_TYPE 0x02
#define USB_DEVICE_DESCRIPTOR_TYPE 0x01
#define REQUEST_DEVICETOHOST_CLASS_INTERFACE 0xA1
#define REQUEST_HOSTTODEVICE_CLASS_INTERFACE 0x21
#define USB_ENDPOINT_TYPE_BULK 0x02
#define USB_ENDPOINT_TYPE_INTERRUPT 0x03
#define USB_ENDPOINT_IN(n) (0x80 | (n))
#define USB_ENDPOINT_OUT(n) (n)
// Campos de UOTGHS_DEVEPTCFG del SAM3X (CMSIS component_uotghs.h), que es lo
// que el core guarda en EndPoints[]: EPBK son los bits 2..3, EPDIR el 8 y
// ALLOC el 1. Reproducir el layout real importa porque msc.cpp toca bits.
#define UOTGHS_DEVEPTCFG_ALLOC (0x1u << 1)
#define UOTGHS_DEVEPTCFG_EPBK_1_BANK (0x0u << 2)
#define UOTGHS_DEVEPTCFG_EPBK_2_BANK (0x1u << 2)
#define UOTGHS_DEVEPTCFG_EPBK_Msk (0x3u << 2)
#define UOTGHS_DEVEPTCFG_EPSIZE_64_BYTE (0x3u << 4)
#define UOTGHS_DEVEPTCFG_EPSIZE_512_BYTE (0x6u << 4)
#define UOTGHS_DEVEPTCFG_EPDIR_IN (0x1u << 8)
#define UOTGHS_DEVEPTCFG_EPTYPE_BLK (0x2u << 11)
#define UOTGHS_DEVEPTCFG_EPTYPE_INTRPT (0x3u << 11)
#define UOTGHS_DEVEPTCFG_NBTRANS_1_TRANS (0x1u << 13)
#define EP_TYPE_BULK_OUT (UOTGHS_DEVEPTCFG_EPSIZE_512_BYTE | UOTGHS_DEVEPTCFG_EPTYPE_BLK | \
                          UOTGHS_DEVEPTCFG_EPBK_2_BANK | UOTGHS_DEVEPTCFG_NBTRANS_1_TRANS | \
                          UOTGHS_DEVEPTCFG_ALLOC)
#define EP_TYPE_BULK_IN (UOTGHS_DEVEPTCFG_EPSIZE_512_BYTE | UOTGHS_DEVEPTCFG_EPDIR_IN | \
                         UOTGHS_DEVEPTCFG_EPTYPE_BLK | UOTGHS_DEVEPTCFG_EPBK_2_BANK | \
                         UOTGHS_DEVEPTCFG_NBTRANS_1_TRANS | UOTGHS_DEVEPTCFG_ALLOC)
#define EP_TYPE_INTERRUPT_IN (UOTGHS_DEVEPTCFG_EPSIZE_64_BYTE | UOTGHS_DEVEPTCFG_EPDIR_IN | \
                              UOTGHS_DEVEPTCFG_EPTYPE_INTRPT | UOTGHS_DEVEPTCFG_EPBK_2_BANK | \
                              UOTGHS_DEVEPTCFG_NBTRANS_1_TRANS | UOTGHS_DEVEPTCFG_ALLOC)

struct InterfaceDescriptor {
  uint8_t length, type, number, alt, numEndpoints, interfaceClass, interfaceSubClass, protocol, iInterface;
};
struct EndpointDescriptor {
  uint8_t length, address, attributes;
  uint16_t packetSize;
  uint8_t interval;
};
struct DeviceDescriptor {
  uint8_t length, type, usbVersionL, usbVersionH, deviceClass, deviceSubClass, deviceProtocol,
      endpointSize, vendorIdL, vendorIdH, productIdL, productIdH, deviceVersionL, deviceVersionH,
      iManufacturer, iProduct, iSerialNumber, numConfigurations;
};
struct ConfigDescriptor {
  uint8_t length, type;
  uint16_t totalLength;
  uint8_t numInterfaces, configuration, attributes, idleTime, vbus;
};

struct MSCDescriptor {
  InterfaceDescriptor msc;
  EndpointDescriptor in;
  EndpointDescriptor out;
};

#define D_INTERFACE(_n, _numEndpoints, _class, _subClass, _protocol) \
  { 9, 4, (uint8_t)(_n), 0, (uint8_t)(_numEndpoints), (uint8_t)(_class), (uint8_t)(_subClass), (uint8_t)(_protocol), 0 }
#define D_ENDPOINT(_addr, _attr, _packetSize, _interval) \
  { 7, (uint8_t)(_addr), (uint8_t)(_attr), (uint16_t)(_packetSize), (uint8_t)(_interval) }

// En el core real es una union (wValue / wValueL + wValueH); aqui solo hace
// falta la forma partida, que es la que usa el firmware.
struct USBSetup {
  uint8_t bmRequestType;
  uint8_t bRequest;
  uint8_t wValueL;
  uint8_t wValueH;
  uint16_t wIndex;
  uint16_t wLength;
};

class PluggableUSBModule {
public:
  PluggableUSBModule(uint8_t numEps, uint8_t numIfs, uint32_t *epType)
      : numEndpoints(numEps), numInterfaces(numIfs), endpointType(epType) {}

protected:
  virtual bool setup(USBSetup &setup) = 0;
  virtual int getInterface(uint8_t *interfaceCount) = 0;
  virtual int getDescriptor(USBSetup &setup) = 0;
  virtual uint8_t getShortName(char *name) { name[0] = 'A'; return 1; }

  uint8_t pluggedInterface = 0;
  uint8_t pluggedEndpoint = 0;
  const uint8_t numEndpoints;
  const uint8_t numInterfaces;
  const uint32_t *endpointType;
  PluggableUSBModule *next = nullptr;

  friend class PluggableUSB_;
};

class PluggableUSB_ {
public:
  bool plug(PluggableUSBModule *) { return true; }
  int getInterface(uint8_t *) { return 0; }
  int getDescriptor(USBSetup &) { return 0; }
  bool setup(USBSetup &) { return false; }
  void getShortName(char *s) { s[0] = 0; }
};

inline PluggableUSB_ &PluggableUSB() {
  static PluggableUSB_ obj;
  return obj;
}

class USBDeviceClass {
public:
  bool configured() const { return true; }
  void attach() {}
};
extern USBDeviceClass USBDevice;

uint32_t USBD_Available(uint32_t ep);
uint32_t USBD_Recv(uint32_t ep, void *d, uint32_t len);
uint32_t USBD_Send(uint32_t ep, const void *d, uint32_t len);
int USBD_SendControl(uint8_t flags, const void *d, uint32_t len);

// Registros UOTGHS que usa msc.cpp para mandar paquetes con limite de espera.
struct MockUotghs {
  uint32_t UOTGHS_DEVEPTISR[10];
  uint32_t UOTGHS_DEVEPTICR[10];
  uint32_t UOTGHS_DEVEPTIDR[10];
};
extern MockUotghs g_mockUotghs;
#define UOTGHS (&g_mockUotghs)
#define UOTGHS_DEVEPTISR_TXINI (0x1u << 0)
#define UOTGHS_DEVEPTICR_TXINIC (0x1u << 0)
#define UOTGHS_DEVEPTIDR_FIFOCONC (0x1u << 14)
#define UOTGHS_RAM_ADDR (0x20180000u)
// Macros de acceso del core (system/libsam/include/uotghs_device.h): msc.cpp
// las usa en lugar de tocar registros a mano.
#define Is_udd_in_send(ep) (g_mockUotghs.UOTGHS_DEVEPTISR[ep] & UOTGHS_DEVEPTISR_TXINI)
#define udd_ack_in_send(ep) (g_mockUotghs.UOTGHS_DEVEPTICR[ep] = UOTGHS_DEVEPTICR_TXINIC)
#define udd_ack_fifocon(ep) (g_mockUotghs.UOTGHS_DEVEPTIDR[ep] = UOTGHS_DEVEPTIDR_FIFOCONC)
#define udd_get_endpoint_fifo_access8(ep) (&(((volatile uint8_t (*)[64])(g_mockFifo))[(ep) - 4])[0])
extern uint8_t g_mockFifo[3][64];

#endif // MOCK_PLUGGABLE_USB_H
