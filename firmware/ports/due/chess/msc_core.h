#ifndef MSC_CORE_H
#define MSC_CORE_H

#include <stdint.h>

struct MscReply {
  const uint8_t *data;
  uint32_t data_len;
  uint32_t expected;
  bool data_out;
  uint8_t status;
};

// Procesa un CBW de Bulk-Only Transport y ejecuta el comando SCSI.
// Devuelve false si el CBW es invalido. `sense_key` conserva el ultimo error.
bool msc_scsi_command(const uint8_t *cbw, const uint8_t *image, uint32_t image_size,
                      uint8_t *scratch, uint32_t scratch_size,
                      MscReply *reply, uint8_t *sense_key);

// Construye las 13 bytes de CSW.
void msc_make_csw(uint32_t tag, uint32_t residue, uint8_t status, uint8_t out[13]);

// Detecta Windows por las peticiones de descriptores de cadena durante la
// enumeracion: Windows pide el descriptor MS OS (indice 0xEE) la primera vez y
// cadenas con wLength=4; Linux pide todas con wLength=0xFF.
struct MscOsDetect {
  uint8_t count;
  uint8_t ff;
  uint8_t four;
  uint8_t two;
  bool windows;
};

void msc_os_string(MscOsDetect *d, uint8_t index, uint16_t wLength);

#endif
