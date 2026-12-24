#include "msc.h"
#include "msc_core.h"
#include "msc_image.h"

#include <Arduino.h>
#include "USB/PluggableUSB.h"

// Un solo banco: el USB de la Due tiene 4 KB de DPRAM y CDC+HID+MSC con
// doble banco piden 4416 bytes; al configurar se cuelga la enumeracion.
static uint32_t mscEpTypes[2] = {
  EP_TYPE_BULK_OUT & ~UOTGHS_DEVEPTCFG_EPBK_Msk,
  EP_TYPE_BULK_IN & ~UOTGHS_DEVEPTCFG_EPBK_Msk
};

// Banco unico: los bits 2..3 de UOTGHS_DEVEPTCFG (EPBK) pasan a 1 banco, que
// ahorra 1024 bytes de los 4 KB de DPRAM. La mascara no puede tocar EPDIR
// (bit 8), EPSIZE (4..6), EPTYPE (11..12) ni ALLOC (bit 1); si alguien cambia
// la expresion, esto falla al compilar en vez de colgar la enumeracion.
static_assert(((EP_TYPE_BULK_IN & ~UOTGHS_DEVEPTCFG_EPBK_Msk) & UOTGHS_DEVEPTCFG_EPBK_Msk) == 0,
              "msc: el endpoint IN debe quedar en banco unico");
static_assert(((EP_TYPE_BULK_IN & ~UOTGHS_DEVEPTCFG_EPBK_Msk) & UOTGHS_DEVEPTCFG_EPDIR_IN) != 0,
              "msc: la mascara borro la direccion IN");
static_assert(((EP_TYPE_BULK_OUT & ~UOTGHS_DEVEPTCFG_EPBK_Msk) & UOTGHS_DEVEPTCFG_EPDIR_IN) == 0,
              "msc: el endpoint OUT no puede quedar en IN");
static_assert(((EP_TYPE_BULK_OUT & ~UOTGHS_DEVEPTCFG_EPBK_Msk) & UOTGHS_DEVEPTCFG_ALLOC) != 0,
              "msc: la mascara borro el bit ALLOC");
static_assert(((EP_TYPE_BULK_IN & ~UOTGHS_DEVEPTCFG_EPBK_Msk) & (0x7u << 4)) ==
                  UOTGHS_DEVEPTCFG_EPSIZE_512_BYTE,
              "msc: el tamano de paquete debe seguir siendo 512 bytes");

// Espera maxima por paquete IN. Si el host aborta la transferencia (Windows
// lo hace al recuperar el bot), UDD_Send se quedaria bloqueado para siempre
// dentro del bucle: se prefiere abandonar el comando y seguir vivo.
#ifndef MSC_SEND_TIMEOUT_MS
#define MSC_SEND_TIMEOUT_MS 250
#endif
static bool hostSeen = false;
static bool mediaRead = false;
static unsigned long mediaAt = 0;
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
        sendIn(pluggedEndpoint + 1, csw, 13);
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

  // Un paquete bulk IN, con límite de espera. USBD_Send() interna espera a que
  // el banco quede libre sin timeout: si el host se fue, el bucle del core se
  // cuelga y la Due deja de responder tambien por CDC y por teclado. Aqui se
  // replica la secuencia del core (esperar TXINI, volcar el FIFO, comprometer
  // el banco) pero abandonando si el host desaparece.
  bool sendPacket(uint32_t ep, const uint8_t *src, uint32_t len) {
    if (!USBDevice.configured()) return false;
    unsigned long t0 = millis();
    while (!Is_udd_in_send(ep)) {
      if (!USBDevice.configured()) return false;
      if ((unsigned long)(millis() - t0) > MSC_SEND_TIMEOUT_MS) return false;
    }
    volatile uint8_t *fifo = udd_get_endpoint_fifo_access8(ep);
    for (uint32_t i = 0; i < len; i++) fifo[i] = src ? src[i] : 0;
    udd_ack_in_send(ep);
    udd_ack_fifocon(ep);
    return true;
  }

  // Fase de datos IN completa: paquetes de hasta MSC_MAX_PACKET y, si la
  // longitud es multiplo del tamano de paquete, un ultimo paquete de tamano
  // cero (ZLP). Sin ese ZLP Windows no cierra la fase y la unidad no se monta;
  // Linux mira la longitud del CBW y por eso alli si funciona. len==0 manda un ZLP.
  bool sendIn(uint32_t ep, const uint8_t *src, uint32_t len) {
    MscDataPhase plan;
    msc_plan_in(len, MSC_MAX_PACKET, &plan);
    if (len == 0) return sendPacket(ep, src, 0);
    const uint8_t *p = src;
    for (uint32_t i = 0; i < plan.packets; i++) {
      uint32_t n = (i + 1 == plan.packets) ? plan.last_len : MSC_MAX_PACKET;
      if (!sendPacket(ep, p, n)) return false;
      if (p) p += n;
    }
    if (plan.zlp && !sendPacket(ep, src, 0)) return false;
    return true;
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
      sendIn(pluggedEndpoint + 1, csw, 13);
    }
  }

  void handleCbw() {
    uint32_t tag = (uint32_t)cbw[4] | ((uint32_t)cbw[5] << 8) |
                   ((uint32_t)cbw[6] << 16) | ((uint32_t)cbw[7] << 24);
    hostSeen = true;
    MscReply reply;
    bool ok = msc_scsi_command(cbw, MSC_IMAGE, MSC_IMAGE_SIZE, scratch,
                               sizeof(scratch), &reply, &senseKey);
    // Prueba de que el sistema operativo ya esta montando la unidad (no solo
    // enumerando el dispositivo). Es mucho antes que la letra de unidad este
    // lista, pero es la senal mas temprana util para decidir cuando teclear.
    if (ok && reply.media_read) {
      if (!mediaRead) mediaAt = millis();
      mediaRead = true;
    }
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
        if (!sendIn(pluggedEndpoint + 1, reply.data, n)) {
          resetBot(); // el host se fue: nada a que responder
          return;
        }
        sent = n;
      } else if (!sendIn(pluggedEndpoint + 1, 0, reply.expected)) {
        resetBot();
        return;
      } else {
        sent = reply.expected;
      }
    }
    uint8_t csw[13];
    msc_make_csw(tag, reply.expected - sent, reply.status, csw);
    sendIn(pluggedEndpoint + 1, csw, 13);
  }
};

static MscUsb mscUsb;

void msc_poll() { mscUsb.poll(); }
bool msc_host_seen() { return hostSeen; }
bool msc_host_windows() { return osDetect.windows; }
bool msc_media_read() { return mediaRead; }
unsigned long msc_media_at() { return mediaAt; }
