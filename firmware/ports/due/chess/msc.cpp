#include "msc.h"
#include "msc_core.h"
#include "msc_image.h"

#include <Arduino.h>
#include "USB/PluggableUSB.h"

// Un solo banco: el USB de la Due tiene 4 KB de DPRAM y CDC+HID+MSC con
// doble banco piden 4416 bytes; al configurar se cuelga la enumeracion.
static uint32_t mscEpTypes[2] = {
  EP_TYPE_BULK_OUT & ~(3u << 2),
  EP_TYPE_BULK_IN & ~(3u << 2)
};
static bool hostSeen = false;
static MscOsDetect osDetect;

class MscUsb : public PluggableUSBModule {
public:
  MscUsb() : PluggableUSBModule(2, 1, mscEpTypes), state(IDLE), cbwLen(0),
             drainLeft(0), drainTag(0), drainStart(0), senseKey(0) {
    PluggableUSB().plug(this);
  }

  int getInterface(uint8_t *interfaceCount) {
    *interfaceCount += 1;
    MSCDescriptor desc = {
      D_INTERFACE(pluggedInterface, 2, USB_DEVICE_CLASS_STORAGE,
                  MSC_SUBCLASS_SCSI, MSC_PROTOCOL_BULK_ONLY),
      D_ENDPOINT(USB_ENDPOINT_IN(pluggedEndpoint + 1), USB_ENDPOINT_TYPE_BULK, 512, 0),
      D_ENDPOINT(USB_ENDPOINT_OUT(pluggedEndpoint), USB_ENDPOINT_TYPE_BULK, 512, 0)
    };
    return USBD_SendControl(0, &desc, sizeof(desc));
  }

  int getDescriptor(USBSetup &setup) {
    if (setup.bRequest == GET_DESCRIPTOR &&
        setup.wValueH == USB_STRING_DESCRIPTOR_TYPE) {
      msc_os_string(&osDetect, setup.wValueL, setup.wLength);
    }
    return 0;
  }

  bool setup(USBSetup &setup) {
    if (setup.wIndex != pluggedInterface) return false;
    uint8_t rt = setup.bmRequestType;
    uint8_t r = setup.bRequest;
    if (rt == REQUEST_DEVICETOHOST_CLASS_INTERFACE && r == MSC_GET_MAX_LUN) {
      hostSeen = true;
      uint8_t zero = 0;
      USBD_SendControl(0, &zero, 1);
      return true;
    }
    if (rt == REQUEST_HOSTTODEVICE_CLASS_INTERFACE && r == MSC_RESET) {
      resetBot();
      return true;
    }
    return false;
  }

  void poll() {
    if (!USBDevice.configured()) {
      resetBot();
      return;
    }
    if (state == DRAIN) {
      drainOut();
      if (state == DRAIN && (millis() - drainStart) > 5000) {
        uint8_t csw[13];
        msc_make_csw(drainTag, drainLeft, 1, csw);
        USBD_Send(pluggedEndpoint + 1, csw, 13);
        resetBot();
      }
      return;
    }

    while (cbwLen < sizeof(cbw)) {
      uint32_t avail = USBD_Available(pluggedEndpoint);
      if (!avail) break;
      uint32_t want = sizeof(cbw) - cbwLen;
      if (want > avail) want = avail;
      uint32_t got = USBD_Recv(pluggedEndpoint, cbw + cbwLen, want);
      if (!got || got > want) break;
      cbwLen += got;
    }
    if (cbwLen < sizeof(cbw)) return;
    handleCbw();
  }

private:
  enum State { IDLE, DRAIN };
  uint8_t cbw[31];
  uint8_t scratch[128];
  State state;
  uint32_t cbwLen;
  uint32_t drainLeft;
  uint32_t drainTag;
  unsigned long drainStart;
  uint8_t senseKey;

  void resetBot() {
    cbwLen = 0;
    drainLeft = 0;
    state = IDLE;
  }

  void sendZeros(uint32_t ep, uint32_t len) {
    static const uint8_t zeros[512] = {0};
    while (len) {
      uint32_t n = len < sizeof(zeros) ? len : sizeof(zeros);
      USBD_Send(ep, zeros, n);
      len -= n;
    }
  }

  void drainOut() {
    uint8_t tmp[64];
    while (drainLeft > 0) {
      uint32_t avail = USBD_Available(pluggedEndpoint);
      if (!avail) break;
      uint32_t want = drainLeft < sizeof(tmp) ? drainLeft : sizeof(tmp);
      if (want > avail) want = avail;
      uint32_t got = USBD_Recv(pluggedEndpoint, tmp, want);
      if (!got || got > want) break;
      drainLeft -= got;
    }
    if (drainLeft == 0) {
      uint8_t csw[13];
      msc_make_csw(drainTag, 0, 1, csw);
      resetBot();
      USBD_Send(pluggedEndpoint + 1, csw, 13);
    }
  }

  void handleCbw() {
    uint32_t tag = (uint32_t)cbw[4] | ((uint32_t)cbw[5] << 8) |
                   ((uint32_t)cbw[6] << 16) | ((uint32_t)cbw[7] << 24);
    hostSeen = true;
    MscReply reply;
    bool ok = msc_scsi_command(cbw, MSC_IMAGE, MSC_IMAGE_SIZE, scratch,
                               sizeof(scratch), &reply, &senseKey);
    cbwLen = 0;
    if (!ok) {
      resetBot();
      return;
    }
    if (reply.data_out) {
      state = DRAIN;
      drainLeft = reply.expected;
      drainTag = tag;
      drainStart = millis();
      drainOut();
      return;
    }

    uint32_t sent = 0;
    if (reply.expected > 0) {
      if (reply.status == 0 && reply.data && reply.data_len > 0) {
        uint32_t n = reply.data_len < reply.expected ? reply.data_len : reply.expected;
        USBD_Send(pluggedEndpoint + 1, reply.data, n);
        sent = n;
      } else {
        sendZeros(pluggedEndpoint + 1, reply.expected);
        sent = reply.expected;
      }
    }
    uint8_t csw[13];
    msc_make_csw(tag, reply.expected - sent, reply.status, csw);
    USBD_Send(pluggedEndpoint + 1, csw, 13);
  }
};

static MscUsb mscUsb;

void msc_poll() { mscUsb.poll(); }
bool msc_host_seen() { return hostSeen; }
bool msc_host_windows() { return osDetect.windows; }
