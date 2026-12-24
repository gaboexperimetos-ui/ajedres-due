#include "../chess/msc_core.h"
#include <cstdio>
#include <cstring>

static int fails = 0;

static void check(const char *name, bool ok) {
  if (!ok) {
    std::printf("FAIL %s\n", name);
    fails++;
  }
}

static void make_cbw(uint8_t cbw[31], const uint8_t *cdb, uint8_t cblen,
                     uint32_t len, bool in) {
  std::memset(cbw, 0, 31);
  uint32_t sig = 0x43425355u;
  uint32_t tag = 0x12345678u;
  std::memcpy(cbw, &sig, 4);
  std::memcpy(cbw + 4, &tag, 4);
  std::memcpy(cbw + 8, &len, 4);
  cbw[12] = in ? 0x80 : 0x00;
  cbw[13] = 0;
  cbw[14] = cblen;
  std::memcpy(cbw + 15, cdb, cblen);
}

int main() {
  uint8_t image[4096];
  for (int i = 0; i < 4096; i++) image[i] = (uint8_t)(i * 7 + 3);
  uint8_t scratch[256];
  uint8_t cbw[31];
  uint8_t sense = 0;
  MscReply r;

  uint8_t inquiry[6] = {0x12, 0, 0, 0, 36, 0};
  make_cbw(cbw, inquiry, 6, 36, true);
  check("inquiry ok", msc_scsi_command(cbw, image, sizeof(image), scratch,
                                       sizeof(scratch), &r, &sense));
  check("inquiry status", r.status == 0 && r.data_len == 36 && r.data);
  check("inquiry bytes", r.data[0] == 0 && r.data[1] == 0x80);
  check("inquiry vendor", std::memcmp(r.data + 8, "AJEDREZ ", 8) == 0);

  uint8_t cap[10] = {0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  make_cbw(cbw, cap, 10, 8, true);
  msc_scsi_command(cbw, image, sizeof(image), scratch, sizeof(scratch), &r, &sense);
  check("capacity", r.status == 0 && r.data_len == 8 &&
                        r.data[3] == 7 && r.data[7] == 0x00 && r.data[6] == 2);

  uint8_t read10[10] = {0x28, 0, 0, 0, 0, 1, 0, 0, 2, 0};
  make_cbw(cbw, read10, 10, 1024, true);
  msc_scsi_command(cbw, image, sizeof(image), scratch, sizeof(scratch), &r, &sense);
  check("read10", r.status == 0 && r.data_len == 1024 && r.data == image + 512);

  read10[5] = 7; // LBA 7 = ultimo sector, count 2 se sale
  make_cbw(cbw, read10, 10, 1024, true);
  msc_scsi_command(cbw, image, sizeof(image), scratch, sizeof(scratch), &r, &sense);
  check("read10 fuera", r.status == 1 && sense == 0x05);

  uint8_t req[6] = {0x03, 0, 0, 0, 18, 0};
  make_cbw(cbw, req, 6, 18, true);
  msc_scsi_command(cbw, image, sizeof(image), scratch, sizeof(scratch), &r, &sense);
  check("request sense", r.status == 0 && r.data_len == 18 &&
                             r.data[0] == 0x70 && r.data[2] == 0x05);

  uint8_t write10[10] = {0x2A, 0, 0, 0, 0, 0, 0, 0, 1, 0};
  make_cbw(cbw, write10, 10, 512, false);
  msc_scsi_command(cbw, image, sizeof(image), scratch, sizeof(scratch), &r, &sense);
  check("write protegido", r.status == 1 && sense == 0x07 && r.data_out);

  uint8_t mode6[6] = {0x1A, 0, 0x3F, 0, 192, 0};
  make_cbw(cbw, mode6, 6, 192, true);
  msc_scsi_command(cbw, image, sizeof(image), scratch, sizeof(scratch), &r, &sense);
  check("mode sense wp", r.status == 0 && r.data_len == 4 && (r.data[2] & 0x80));

  uint8_t tur[6] = {0x00, 0, 0, 0, 0, 0};
  make_cbw(cbw, tur, 6, 0, true);
  msc_scsi_command(cbw, image, sizeof(image), scratch, sizeof(scratch), &r, &sense);
  check("test unit ready", r.status == 0 && r.data_len == 0);

  uint8_t csw[13];
  msc_make_csw(0xA1B2C3D4u, 0x11223344u, 1, csw);
  check("csw", csw[0] == 0x55 && csw[1] == 0x53 && csw[2] == 0x42 && csw[3] == 0x53 &&
                   csw[4] == 0xD4 && csw[7] == 0xA1 && csw[8] == 0x44 &&
                   csw[11] == 0x11 && csw[12] == 1);

  cbw[0] = 0;
  check("cbw invalido", !msc_scsi_command(cbw, image, sizeof(image), scratch,
                                          sizeof(scratch), &r, &sense));

  MscOsDetect os = {};
  msc_os_string(&os, 0, 0xFF);
  msc_os_string(&os, 1, 0xFF);
  msc_os_string(&os, 2, 0xFF);
  check("linux no es windows", !os.windows);
  msc_os_string(&os, 0xEE, 0xFF);
  check("ms os es windows", os.windows);

  MscOsDetect w = {};
  msc_os_string(&w, 0, 0xFF);
  msc_os_string(&w, 1, 0xFF);
  msc_os_string(&w, 2, 0x04);
  check("windows sin 0xEE", w.windows);

  MscOsDetect m = {};
  uint16_t mac[] = {0x02, 0x24, 0x02, 0x28, 0xFF};
  for (int i = 0; i < 5; i++) msc_os_string(&m, 0, mac[i]);
  check("mac no es windows", !m.windows);

  if (fails) {
    std::printf("%d FALLOS MSC\n", fails);
    return 1;
  }
  std::printf("MSC OK\n");
  return 0;
}
