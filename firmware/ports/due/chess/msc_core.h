#ifndef MSC_CORE_H
#define MSC_CORE_H

#include <stdint.h>

struct MscReply {
  const uint8_t *data;
  uint32_t data_len;
  uint32_t expected;
  bool data_out;
  bool media_read;  // se sirvieron datos de la imagen: el SO esta montando
  uint8_t status;
};

// Tamano de paquete bulk del USB nativo de la Due (alta velocidad).
#define MSC_MAX_PACKET 512u

// Plan de la fase de datos IN: cuantos paquetes de hasta MSC_MAX_PACKET hay
// que mandar y si hace falta un paquete de tamano cero para cerrar la fase.
// Sin ese ZLP el host no da por terminada la transferencia: Linux se fija en
// la longitud esperada del CBW y sobrevive; Windows espera el paquete corto
// y agota el timeout (la unidad nunca llega a montarse).
struct MscDataPhase {
  uint32_t packets;
  uint32_t last_len;
  bool zlp;
};

void msc_plan_in(uint32_t len, uint32_t mps, MscDataPhase *plan);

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
