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

static void put_be32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24);
  p[1] = (uint8_t)(v >> 16);
  p[2] = (uint8_t)(v >> 8);
  p[3] = (uint8_t)v;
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

    case 0x1A: // MODE SENSE(6)
      if (scratch_size >= 4) {
        memset(scratch, 0, 4);
        scratch[0] = 3;
        scratch[2] = 0x80; // escritura protegida
        reply->data = scratch; reply->data_len = 4; reply->status = 0;
      }
      break;

    case 0x5A: // MODE SENSE(10)
      if (scratch_size >= 8) {
        memset(scratch, 0, 8);
        scratch[1] = 6;
        scratch[3] = 0x80;
        reply->data = scratch; reply->data_len = 8; reply->status = 0;
      }
      break;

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
        put_be32(scratch, 8);
        reply->data = scratch; reply->data_len = 16; reply->status = 0;
      }
      break;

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
