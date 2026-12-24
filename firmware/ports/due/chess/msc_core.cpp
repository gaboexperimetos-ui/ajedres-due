#include "msc_core.h"
#include <string.h>

static uint32_t get_le32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t get_be16(const uint8_t *p) {
  return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

static uint32_t get_be32(const uint8_t *p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void put_be16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)(v >> 8);
  p[1] = (uint8_t)v;
}

static void put_be32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)v;
}

void msc_plan_in(uint32_t len, uint32_t mps, MscDataPhase *plan) {
  if (!plan) return;
  if (mps == 0) mps = MSC_MAX_PACKET;
  plan->packets = 0;
  plan->last_len = 0;
  plan->zlp = false;
  if (len == 0) return;
  plan->packets = (len + mps - 1) / mps;
  uint32_t rem = len % mps;
  plan->last_len = rem ? rem : mps;
  plan->zlp = (rem == 0); // sin paquete corto ni ZLP el host no cierra la fase
}

// Paginas de modo (0x01 recuperacion de errores, 0x03 formato, 0x04 disco
// rigido). Geometria coherente con el BPB de la imagen FAT12.
static uint32_t put_mode_pages(uint8_t *out, uint32_t max, uint8_t page, bool all,
                               uint32_t heads, uint32_t sectors, uint32_t cylinders) {
  uint32_t n = 0;
  static const uint8_t p1[] = {
    0x01, 0x0A, 0x08, 0x08, 0x40, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00
  };
  uint8_t p3[] = {
    0x03, 0x16, 0x00, 0x00, (uint8_t)(heads >> 8), (uint8_t)heads,
    (uint8_t)(sectors >> 8), (uint8_t)sectors, 0x02, 0x00,
    0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00
  };
  uint8_t p4[] = {
    0x04, 0x16, (uint8_t)(cylinders >> 8), (uint8_t)cylinders,
    (uint8_t)(heads >> 8), (uint8_t)heads,
    (uint8_t)(sectors >> 8), (uint8_t)sectors, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00
  };
  if (all || page == 0x01) {
    if (n + sizeof(p1) > max) return n;
    memcpy(out + n, p1, sizeof(p1));
    n += (uint32_t)sizeof(p1);
  }
  if (all || page == 0x03) {
    if (n + sizeof(p3) > max) return n;
    memcpy(out + n, p3, sizeof(p3));
    n += (uint32_t)sizeof(p3);
  }
  if (all || page == 0x04) {
    if (n + sizeof(p4) > max) return n;
    memcpy(out + n, p4, sizeof(p4));
    n += (uint32_t)sizeof(p4);
  }
  return n;
}

static void fail(MscReply *reply, uint8_t *sense_key, uint8_t key) {
  reply->status = 1;
  *sense_key = key;
}

void msc_make_csw(uint32_t tag, uint32_t residue, uint8_t status, uint8_t out[13]) {
  out[0] = 0x55; // "USBS"
  out[1] = 0x53;
  out[2] = 0x42;
  out[3] = 0x53;
  out[4] = (uint8_t)tag;
  out[5] = (uint8_t)(tag >> 8);
  out[6] = (uint8_t)(tag >> 16);
  out[7] = (uint8_t)(tag >> 24);
  out[8] = (uint8_t)residue;
  out[9] = (uint8_t)(residue >> 8);
  out[10] = (uint8_t)(residue >> 16);
  out[11] = (uint8_t)(residue >> 24);
  out[12] = status;
}

bool msc_scsi_command(const uint8_t *cbw, const uint8_t *image, uint32_t image_size,
                      uint8_t *scratch, uint32_t scratch_size,
                      MscReply *reply, uint8_t *sense_key) {
  memset(reply, 0, sizeof(*reply));
  reply->expected = get_le32(cbw + 8);
  bool host_out = (cbw[12] & 0x80) == 0;
  reply->data_out = host_out && reply->expected > 0;
  reply->status = 1;

  if (get_le32(cbw) != 0x43425355u) return false;
  uint8_t cblen = cbw[14] & 0x1F;
  uint8_t lun = cbw[13] & 0x0F;
  if (cblen == 0 || cblen > 16 || lun != 0) {
    fail(reply, sense_key, 0x05);
    return true;
  }

  const uint8_t *cdb = cbw + 15;
  uint8_t op = cdb[0];
  uint32_t blocks = image_size / 512;

  switch (op) {
    case 0x00: // TEST UNIT READY
      reply->status = 0;
      break;

    case 0x03: { // REQUEST SENSE
      if (scratch_size >= 18) {
        memset(scratch, 0, 18);
        scratch[0] = 0x70;
        scratch[2] = *sense_key;
        scratch[7] = 10;
        scratch[12] = (*sense_key == 0x07) ? 0x27 : ((*sense_key == 0x05) ? 0x20 : 0x00);
        reply->data = scratch;
        reply->data_len = 18;
        reply->status = 0;
        *sense_key = 0;
      }
      break;
    }

    case 0x12: { // INQUIRY
      if (cdb[1] & 0x01) {
        uint8_t page = cdb[2];
        if (page == 0x00 && scratch_size >= 7) {
          scratch[0] = 0; scratch[1] = 0; scratch[2] = 0; scratch[3] = 3;
          scratch[4] = 0x00; scratch[5] = 0x80; scratch[6] = 0x83;
          reply->data = scratch; reply->data_len = 7; reply->status = 0;
        } else if (page == 0x80 && scratch_size >= 12) {
          memset(scratch, 0, 12);
          scratch[0] = 0; scratch[1] = 0x80; scratch[2] = 0; scratch[3] = 8;
          memcpy(scratch + 4, "AJEDREZ1", 8);
          reply->data = scratch; reply->data_len = 12; reply->status = 0;
        } else {
          fail(reply, sense_key, 0x05);
        }
      } else if (scratch_size >= 36) {
        memset(scratch, 0, 36);
        scratch[0] = 0x00;
        scratch[1] = 0x80; // removible
        scratch[2] = 0x04; // SPC-2
        scratch[3] = 0x02;
        scratch[4] = 31;
        memcpy(scratch + 8, "AJEDREZ ", 8);
        memcpy(scratch + 16, "DUE STORAGE     ", 16);
        memcpy(scratch + 32, "1.0 ", 4);
        reply->data = scratch; reply->data_len = 36; reply->status = 0;
      }
      break;
    }

    case 0x25: // READ CAPACITY(10)
      if (blocks == 0) {
        fail(reply, sense_key, 0x05);
      } else if (scratch_size >= 8) {
        put_be32(scratch, blocks - 1);
        put_be32(scratch + 4, 512);
        reply->data = scratch; reply->data_len = 8; reply->status = 0;
      }
      break;

    case 0x9E: // READ CAPACITY(16)
      if ((cdb[1] & 0x1F) != 0x10 || blocks == 0) {
        fail(reply, sense_key, 0x05);
      } else if (scratch_size >= 32) {
        memset(scratch, 0, 32);
        put_be32(scratch + 4, blocks - 1);
        put_be32(scratch + 8, 512);
        reply->data = scratch; reply->data_len = 32; reply->status = 0;
      }
      break;

    case 0x23: // READ FORMAT CAPACITIES
      if (scratch_size >= 12) {
        memset(scratch, 0, 12);
        put_be32(scratch, 8);
        put_be32(scratch + 4, blocks);
        scratch[8] = 0x02; // formatted media
        scratch[9] = 0x00; scratch[10] = 0x02; scratch[11] = 0x00; // 512
        reply->data = scratch; reply->data_len = 12; reply->status = 0;
      }
      break;

    case 0x1A: { // MODE SENSE(6)
      // Windows necesita el descriptor de bloque (tamano de sector) junto con
      // el bit de proteccion de escritura; sin él el volumen puede no montarse.
      uint8_t page = cdb[2] & 0x3F;
      bool all = (page == 0x3F);
      uint32_t alloc = cdb[4];
      if (scratch_size >= 12) {
        memset(scratch, 0, scratch_size < 128 ? scratch_size : 128);
        uint32_t pages = put_mode_pages(scratch + 12, scratch_size - 12, page, all,
                                       2, 32, blocks / 64 ? blocks / 64 : 1);
        uint32_t total = 4u + 8u + pages;
        scratch[0] = (uint8_t)(total - 1); // bytes de modo que siguen
        scratch[2] = 0x80;                 // escritura protegida
        scratch[3] = 0x08;                 // longitud del descriptor de bloque
        scratch[6] = (uint8_t)(blocks >> 16);
        scratch[7] = (uint8_t)(blocks >> 8);
        scratch[8] = (uint8_t)blocks;      // numero de bloques (24 bits)
        scratch[10] = 0x02;
        scratch[11] = 0x00;                // 512 bytes por bloque
        if (alloc && total > alloc) total = alloc;
        reply->data = scratch; reply->data_len = total; reply->status = 0;
      }
      break;
    }

    case 0x5A: { // MODE SENSE(10)
      uint8_t page = cdb[2] & 0x3F;
      bool all = (page == 0x3F);
      uint32_t alloc = get_be16(cdb + 8);
      if (scratch_size >= 20) {
        memset(scratch, 0, scratch_size < 128 ? scratch_size : 128);
        uint32_t pages = put_mode_pages(scratch + 20, scratch_size - 20, page, all,
                                       2, 32, blocks / 64 ? blocks / 64 : 1);
        uint32_t total = 8u + 12u + pages;
        put_be16(scratch, (uint16_t)(total - 2)); // bytes de modo que siguen
        scratch[3] = 0x80;                  // escritura protegida
        scratch[7] = 0x0C;                  // longitud del descriptor (12)
        // En el descriptor de 12 bytes el recuento va en 4..7 y el tamano de
        // bloque al final (10..11), como en el de 8 bytes.
        put_be32(scratch + 12, blocks);     // numero de bloques
        scratch[18] = 0x02;
        scratch[19] = 0x00;                 // 512 bytes por bloque
        if (alloc && total > alloc) total = alloc;
        reply->data = scratch; reply->data_len = total; reply->status = 0;
      }
      break;
    }

    case 0x1B: // START STOP UNIT
    case 0x1E: // PREVENT ALLOW MEDIUM REMOVAL
    case 0x2F: // VERIFY(10)
    case 0x35: // SYNCHRONIZE CACHE(10)
    case 0x91: // SYNCHRONIZE CACHE(16)
      reply->status = 0;
      break;

    case 0xA0: // REPORT LUNS
      if (scratch_size >= 16) {
        memset(scratch, 0, 16);
        put_be32(scratch, 8);   // longitud de la lista de LUNs
        put_be32(scratch + 4, 1); // cuantas LUNs hay: decir 0 despista a Windows
        reply->data = scratch; reply->data_len = 16; reply->status = 0;
      }
      break;

    case 0x08: { // READ(6): LBA de 24 bits y conteo de 1 byte (0 = 256)
      uint32_t lba = ((uint32_t)cdb[1] << 16) | ((uint32_t)cdb[2] << 8) | cdb[3];
      uint32_t count = cdb[4] ? cdb[4] : 256;
      if (blocks == 0 || lba >= blocks || count > blocks - lba) {
        fail(reply, sense_key, 0x05);
      } else {
        reply->data = image + lba * 512;
        reply->data_len = count * 512;
        reply->media_read = true;
        reply->status = 0;
      }
      break;
    }

    case 0x28: { // READ(10)
      uint32_t lba = get_be32(cdb + 2);
      uint32_t count = get_be16(cdb + 7);
      if (count == 0) {
        reply->status = 0;
      } else if (blocks == 0 || lba >= blocks || count > blocks - lba) {
        fail(reply, sense_key, 0x05);
      } else {
        reply->data = image + lba * 512;
        reply->data_len = count * 512;
        reply->media_read = true;
        reply->status = 0;
      }
      break;
    }

    case 0x88: { // READ(16): Windows lo manda cuando el INQUIRY declara SPC-2
      // y no sabe que aqui el LBA de 64 bits nunca pasa de 32.
      uint32_t lba = get_be32(cdb + 6); // bytes 2..9: los bajos son 6..9
      uint32_t count = get_be32(cdb + 10);
      if (get_be32(cdb + 2) != 0) {
        fail(reply, sense_key, 0x05); // LBA por encima de 4 GB: no existe
      } else if (count == 0) {
        reply->status = 0;
      } else if (blocks == 0 || lba >= blocks || count > blocks - lba) {
        fail(reply, sense_key, 0x05);
      } else {
        reply->data = image + lba * 512;
        reply->data_len = count * 512;
        reply->media_read = true;
        reply->status = 0;
      }
      break;
    }

    case 0xA8: { // READ(12)
      uint32_t lba = get_be32(cdb + 2);
      uint32_t count = get_be32(cdb + 6);
      if (count == 0) {
        reply->status = 0;
      } else if (blocks == 0 || lba >= blocks || count > blocks - lba) {
        fail(reply, sense_key, 0x05);
      } else {
        reply->data = image + lba * 512;
        reply->data_len = count * 512;
        reply->media_read = true;
        reply->status = 0;
      }
      break;
    }

    case 0x04: // FORMAT UNIT
    case 0x0A: // WRITE(6)
    case 0x15: // MODE SELECT(6)
    case 0x2A: // WRITE(10)
    case 0x2E: // WRITE AND VERIFY(10)
    case 0x55: // MODE SELECT(10)
    case 0x8A: // WRITE SAME(10)
    case 0x93: // WRITE SAME(16)
    case 0xAA: // WRITE(12)
      fail(reply, sense_key, 0x07); // data protect
      break;

    default:
      fail(reply, sense_key, 0x05);
      break;
  }
  return true;
}

void msc_os_string(MscOsDetect *d, uint8_t index, uint16_t wLength) {
  if (index == 0xEE) d->windows = true;
  d->count++;
  if (wLength == 0x02) d->two++;
  else if (wLength == 0x04) d->four++;
  else if (wLength == 0xFF) d->ff++;
  if (d->count >= 3 && d->ff >= 2 && d->four >= 1 && d->two < 2) {
    d->windows = true;
  }
}
