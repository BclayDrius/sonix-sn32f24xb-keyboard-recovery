/*
 * pagescan - careful single-page ISP tool for a SONiX SN32F24xB in ROM
 *            bootloader mode (USB 0c45:7040).  Built on the SonixFlasherC
 *            sources (device.c, hid_io.c, usb_device_libusb.c, chip.c, mem.c,
 *            log.c); nothing inside the sfc tree is modified.
 *
 * The ISP has NO read command.  The only oracle is the whole-ROM checksum
 * (SN_FLASH->CHKSUM.URCHKSUM, CMD 6).  This tool therefore only ever does
 * things whose effect can be cross-checked against that checksum.
 *
 * Modes
 *   info [--save [FILE]]        read-only: CMD 1 x2 + CMD 6 x2, optional record
 *   validate [PAGE]             4 single-page CMD 5 writes on one page (default
 *                               655) to prove the write path is a plain
 *                               overwrite.  DESTROYS that page's content.
 *   write-file FILE START END   rewrite pages [START,END) one CMD 5 at a time,
 *                               ascending, data taken from FILE at the same
 *                               offset (FILE is a 65536-byte ROM image).
 *   user-mode                   CMD 7 (return to user mode), flash untouched
 *   scan-top / erase-range / selftest
 *                               DISABLED (refuse to run, see disabled_msg()).
 *
 * Commands this tool can send (whitelist enforced in isp_send_cmd):
 *   CMD 1 GET_FW_VERSION, CMD 5 ENABLE_PROGRAM (single page, 1 chunk),
 *   CMD 6 GET_CHECKSUM, CMD 7 RETURN_USER_MODE (user-mode only).
 * It NEVER sends CMD 3 (SET_ENCRYPTION_ALGO: lowering CS1->CS0 mass-erases the
 * ROM) and NEVER sends CMD 4 (ENABLE_ERASE: may be a mass erase); the code for
 * CMD 4 has been removed, not just disabled.
 *
 * Policy: the first anomaly aborts the run.  No write is ever re-sent.  The
 * only repetition is an optional re-read of a GET_REPORT after a USB read
 * error (--read-retries, default 0), which re-sends nothing.
 *
 * Exit codes (stable; also printed by --help)
 *   0  OK            everything requested was done and every check passed
 *   1  PRECONDITION  failed before any CMD 5 was sent (USB, chip, checksum
 *                    unstable / != --expect-checksum, ...): flash untouched
 *   2  USAGE         bad arguments / unreadable input file: nothing was sent
 *   3  REFUSED       safety gate (missing --yes/--expect-checksum, disabled
 *                    mode, range/page gate, CS != 0, sha mismatch): nothing sent
 *   4  FAILED_WRITE  USB error, missing 0xFAFAFAFA ack, wrong command echo,
 *                    wrong last-chunk echo or log failure AFTER a CMD 5 was
 *                    sent: flash state UNCERTAIN
 *   5  MASS_ERASE    checksum 0x0000 / 0x8000 (or "page alone" signature) after
 *                    a single-page write: the ROM was probably wiped
 *   6  MODEL         checksum model violated (validate mismatch, idempotence
 *                    failure, checksum unstable after a write)
 */

#include "chip.h"
#include "config.h"
#include "device.h"
#include "hid_io.h"
#include "log.h"
#include "mem.h"
#include "types.h"
#include "usb_device.h"

#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------------------ */
/* Constants                                                                 */
/* ------------------------------------------------------------------------ */

#define DEFAULT_VID 0x0c45u
#define DEFAULT_PID 0x7040u

#define PAGE_BYTES 64u    /* datasheet 14.2: 1024 pages of 64 bytes           */
#define TOTAL_PAGES 1024u /* ROM_PAGES_SN32F240B in sfc chip.h                */
#define ROM_BYTES (TOTAL_PAGES * PAGE_BYTES) /* 65536                         */
#define LAST_CHUNK_OFF 60u /* completion report echoes the last 4 data bytes  */

#define VALIDATE_DEFAULT_PAGE 655u /* 0xA3C0..0xA3FF                          */
#define RANGE_LO 576u              /* 0x9000                                  */
#define RANGE_HI_EXCL 656u         /* 0xA400                                  */
#define IDEM_PAGE 607u             /* 0x97C0, rewritten once at the end       */

#define SETTLE_DEFAULT_MS 500u
#define SETTLE_MIN_MS 100u
#define SETTLE_MAX_MS 5000u
#define REREAD_GAP_US 100000u /* gap between the two reads of a checksum pair */
#define DEFAULT_DELAY_S 5u

#define RESEARCH_DIR "./"
#define DEFAULT_SAVE_PATH RESEARCH_DIR "isp-info.txt"
#define DEFAULT_WRITE_LOG RESEARCH_DIR "isp-write.log"
#define DEFAULT_VALIDATE_LOG RESEARCH_DIR "isp-validate.log"

/* Whole-ROM checksum if EVERY page except one reads blank, plus that one page
 * holding data with word-sum S:
 *   blank bytes 0xFF: 1023 * 0xFFE0 = 0x8020 (mod 2^16)  -> 0x8020 + S
 *   blank bytes 0x00: 0                                   -> S           */
#define REST_BLANK_FF_SUM 0x8020u

enum {
  RC_OK = 0,
  RC_PRE = 1,
  RC_USAGE = 2,
  RC_REFUSED = 3,
  RC_FAIL_WRITE = 4,
  RC_MASS = 5,
  RC_MODEL = 6
};

typedef enum {
  MODE_NONE,
  MODE_INFO,
  MODE_VALIDATE,
  MODE_WRITE_FILE,
  MODE_USER_MODE
} run_mode_t;

typedef struct {
  uint16_t vid;
  uint16_t pid;
  run_mode_t mode;
  unsigned page;       /* validate            */
  const char *file;    /* write-file          */
  unsigned start;      /* write-file          */
  unsigned end_excl;   /* write-file          */
  const char *log_path;
  const char *save_path;
  bool save;
  unsigned delay_s;
  unsigned settle_ms;
  unsigned read_retries;
  bool yes;
  bool allow_other_id;
  bool allow_other_page;
  bool allow_other_range;
  bool allow_cs_nonzero;
  bool probe_neighbor; /* validate: extra steps on page-1 (sector-erase probe) */
  bool probe_first;    /* write-file: also rewrite the first page at the end   */
  bool debug;
  bool have_expect;
  uint16_t expect;
  bool have_range_sha;
  uint8_t range_sha[32];
} opts_t;

static struct {
  FILE *log;              /* session log, NULL when not logging              */
  bool log_err;           /* a log write/flush failed: no more writes        */
  unsigned read_retries;  /* GET_REPORT re-reads after a USB read error      */
  unsigned settle_us;
  bool wrote;             /* a CMD 5 header has been sent: flash may differ  */
  unsigned cmd5_sent;
} g;

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig) {
  (void)sig;
  g_stop = 1;
}

/* ------------------------------------------------------------------------ */
/* Output: stdout (stable text) + optional timestamped session log           */
/* ------------------------------------------------------------------------ */

static void utc_now(char *out, size_t n, bool with_ms) {
  struct timeval tv;
  struct tm tmv;
  char base[32];
  (void)gettimeofday(&tv, NULL);
  time_t t = tv.tv_sec;
  (void)gmtime_r(&t, &tmv);
  (void)strftime(base, sizeof(base), "%Y-%m-%dT%H:%M:%S", &tmv);
  if (with_ms)
    (void)snprintf(out, n, "%s.%03dZ", base, (int)(tv.tv_usec / 1000));
  else
    (void)snprintf(out, n, "%sZ", base);
}

static void log_line(const char *line) {
  if (!g.log)
    return;
  char ts[40];
  utc_now(ts, sizeof(ts), true);
  if (fprintf(g.log, "[%s] %s\n", ts, line) < 0 || fflush(g.log) != 0)
    g.log_err = true;
}

static void log_sync(void) {
  if (!g.log)
    return;
  if (fflush(g.log) != 0 || fsync(fileno(g.log)) != 0)
    g.log_err = true;
}

static void vsay(bool to_stdout, const char *fmt, va_list ap) PRINTF_LIKE(2, 0);
static void vsay(bool to_stdout, const char *fmt, va_list ap) {
  char line[1536];
  (void)vsnprintf(line, sizeof(line), fmt, ap);
  size_t n = strlen(line);
  while (n > 0 && line[n - 1] == '\n')
    line[--n] = '\0';
  if (to_stdout)
    (void)printf("%s\n", line);
  log_line(line);
}

/* stdout + log */
static void say(const char *fmt, ...) PRINTF_LIKE(1, 2);
static void say(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsay(true, fmt, ap);
  va_end(ap);
}

/* log only */
static void flog(const char *fmt, ...) PRINTF_LIKE(1, 2);
static void flog(const char *fmt, ...) {
  if (!g.log)
    return;
  va_list ap;
  va_start(ap, fmt);
  vsay(false, fmt, ap);
  va_end(ap);
}

static void hex_str(const uint8_t *b, size_t n, char *out, size_t outsz) {
  static const char d[] = "0123456789abcdef";
  if (outsz < 2 * n + 1) {
    if (outsz)
      out[0] = '\0';
    return;
  }
  for (size_t i = 0; i < n; i++) {
    out[2 * i] = d[b[i] >> 4];
    out[2 * i + 1] = d[b[i] & 0x0Fu];
  }
  out[2 * n] = '\0';
}

/* 64-byte report as 4 rows of 16 bytes (stdout + log) */
static void say_hex64(const char *label, const uint8_t *b) {
  say("%s:", label);
  for (size_t row = 0; row < REPORT_SIZE; row += 16) {
    char h[33];
    hex_str(b + row, 16, h, sizeof(h));
    say("    %02zx: %.8s %.8s %.8s %.8s", row, h, h + 8, h + 16, h + 24);
  }
}

/* log-only trace of one report */
static void trace64(const char *dir, const char *what, const uint8_t *b) {
  if (!g.log)
    return;
  char h[2 * REPORT_SIZE + 1];
  hex_str(b, REPORT_SIZE, h, sizeof(h));
  flog("%s %s %s", dir, what, h);
}

/* ------------------------------------------------------------------------ */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------ */

static void settle(void) { (void)usleep(g.settle_us); }

/* 16-bit sum of little-endian 16-bit words: the quantity the ROM checksum
 * accumulates (sfc checksum_calculate() for even lengths).  n must be even. */
static uint16_t sum16le(const uint8_t *p, size_t n) {
  uint16_t s = 0;
  for (size_t i = 0; i + 1 < n; i += 2)
    s = (uint16_t)(s + (uint16_t)(p[i] | (p[i + 1] << 8)));
  return s;
}

static bool is_blank_candidate(uint16_t c) { return c == 0x0000u || c == 0x8000u; }

static const char *cs_text(uint16_t cs) {
  switch (cs_value_to_level(cs)) {
  case 0:
    return "CS0";
  case 1:
    return "CS1";
  case 2:
    return "CS2";
  case 3:
    return "CS3";
  default:
    return "CS?";
  }
}

static bool parse_uint(const char *s, unsigned long max, unsigned *out) {
  if (!s || !*s)
    return false;
  char *end = NULL;
  unsigned long v = strtoul(s, &end, 0);
  if (*end != '\0' || v > max)
    return false;
  *out = (unsigned)v;
  return true;
}

static bool parse_vidpid(const char *s, uint16_t *vid, uint16_t *pid) {
  char *end = NULL;
  unsigned long v = strtoul(s, &end, 16);
  if (end == s || (*end != '/' && *end != ':') || v > 0xFFFFu)
    return false;
  const char *p = end + 1;
  unsigned long q = strtoul(p, &end, 16);
  if (end == p || *end != '\0' || q > 0xFFFFu)
    return false;
  *vid = (uint16_t)v;
  *pid = (uint16_t)q;
  return true;
}

static int hexval(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

static bool parse_hex_bytes(const char *s, uint8_t *out, size_t n) {
  if (!s || strlen(s) != 2 * n)
    return false;
  for (size_t i = 0; i < n; i++) {
    int hi = hexval(s[2 * i]), lo = hexval(s[2 * i + 1]);
    if (hi < 0 || lo < 0)
      return false;
    out[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

/* ------------------------------------------------------------------------ */
/* SHA-256 (FIPS 180-4), self-checked before use                             */
/* ------------------------------------------------------------------------ */

typedef struct {
  uint32_t h[8];
  uint64_t total;
  uint8_t buf[64];
  size_t fill;
} sha256_t;

static const uint32_t sha_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
    0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
    0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
    0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
    0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static uint32_t ror32(uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }

static void sha256_init(sha256_t *c) {
  static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372,
                                 0xa54ff53a, 0x510e527f, 0x9b05688c,
                                 0x1f83d9ab, 0x5be0cd19};
  memcpy(c->h, iv, sizeof(iv));
  c->total = 0;
  c->fill = 0;
}

static void sha256_block(sha256_t *c, const uint8_t *p) {
  uint32_t w[64];
  for (unsigned i = 0; i < 16; i++)
    w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
           ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
  for (unsigned i = 16; i < 64; i++) {
    uint32_t s0 = ror32(w[i - 15], 7) ^ ror32(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = ror32(w[i - 2], 17) ^ ror32(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3];
  uint32_t e = c->h[4], f = c->h[5], gg = c->h[6], h = c->h[7];
  for (unsigned i = 0; i < 64; i++) {
    uint32_t S1 = ror32(e, 6) ^ ror32(e, 11) ^ ror32(e, 25);
    uint32_t ch = (e & f) ^ (~e & gg);
    uint32_t t1 = h + S1 + ch + sha_k[i] + w[i];
    uint32_t S0 = ror32(a, 2) ^ ror32(a, 13) ^ ror32(a, 22);
    uint32_t maj = (a & b) ^ (a & cc) ^ (b & cc);
    uint32_t t2 = S0 + maj;
    h = gg;
    gg = f;
    f = e;
    e = d + t1;
    d = cc;
    cc = b;
    b = a;
    a = t1 + t2;
  }
  c->h[0] += a;
  c->h[1] += b;
  c->h[2] += cc;
  c->h[3] += d;
  c->h[4] += e;
  c->h[5] += f;
  c->h[6] += gg;
  c->h[7] += h;
}

static void sha256_update(sha256_t *c, const uint8_t *p, size_t n) {
  c->total += n;
  while (n > 0) {
    size_t take = 64u - c->fill;
    if (take > n)
      take = n;
    memcpy(c->buf + c->fill, p, take);
    c->fill += take;
    p += take;
    n -= take;
    if (c->fill == 64u) {
      sha256_block(c, c->buf);
      c->fill = 0;
    }
  }
}

static void sha256_final(sha256_t *c, uint8_t out[32]) {
  uint64_t bits = c->total * 8u;
  uint8_t pad = 0x80;
  sha256_update(c, &pad, 1);
  pad = 0;
  while (c->fill != 56u)
    sha256_update(c, &pad, 1);
  uint8_t len[8];
  for (unsigned i = 0; i < 8; i++)
    len[i] = (uint8_t)(bits >> (56u - 8u * i));
  sha256_update(c, len, 8);
  for (unsigned i = 0; i < 8; i++) {
    out[4 * i] = (uint8_t)(c->h[i] >> 24);
    out[4 * i + 1] = (uint8_t)(c->h[i] >> 16);
    out[4 * i + 2] = (uint8_t)(c->h[i] >> 8);
    out[4 * i + 3] = (uint8_t)c->h[i];
  }
}

static void sha256_buf(const uint8_t *p, size_t n, uint8_t out[32]) {
  sha256_t c;
  sha256_init(&c);
  sha256_update(&c, p, n);
  sha256_final(&c, out);
}

/* Known-answer test; guards against a miscompiled / mistyped implementation. */
static bool sha256_selftest(void) {
  static const uint8_t want_abc[32] = {
      0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40,
      0xde, 0x5d, 0xae, 0x22, 0x23, 0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17,
      0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
  static const uint8_t want_empty[32] = {
      0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4,
      0xc8, 0x99, 0x6f, 0xb9, 0x24, 0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b,
      0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55};
  uint8_t d[32];
  sha256_buf((const uint8_t *)"abc", 3, d);
  if (memcmp(d, want_abc, 32) != 0)
    return false;
  sha256_buf((const uint8_t *)"", 0, d);
  return memcmp(d, want_empty, 32) == 0;
}

/* ------------------------------------------------------------------------ */
/* ISP primitives (same wire format as SonixFlasherC 3.1.0)                  */
/* ------------------------------------------------------------------------ */

static void req_init(uint8_t *buf, uint8_t cmd) {
  mem_zero(buf, REPORT_SIZE);
  buf[0] = cmd;
  mem_write_u16_le(buf + 1, CMD_BASE); /* AA 55, same as flash.c / device.c */
}

/* The single choke point for every command report this tool sends through its
 * own code (CMD 7 in user-mode goes through sfc device_reboot_to_user_mode).
 * CMD 3 and CMD 4 can not pass. Never retries. */
static bool isp_send_cmd(device_t *dev, const uint8_t *req) {
  uint8_t cmd = req[0];
  if (cmd != CMD_GET_FW_VERSION && cmd != CMD_GET_CHECKSUM &&
      cmd != CMD_ENABLE_PROGRAM) {
    say("INTERNAL ERROR: refusing to send ISP command 0x%02x (not whitelisted)", cmd);
    return false;
  }
  trace64("TX", cmd == CMD_ENABLE_PROGRAM ? "CMD5-header" : "CMD", req);
  if (!hid_send_report(dev->handle, req, REPORT_SIZE)) {
    say("  ! USB send failed for cmd 0x%02x: %s", cmd, usb_device_error(dev->handle));
    return false;
  }
  return true;
}

/* One GET_REPORT (re-read only after a USB *read error*, at most
 * g.read_retries times, nothing is re-sent).  Requires full 64-byte reply,
 * echo 0x0055AA<cmd> at +0 and 0xFAFAFAFA at +4, exactly like hid_recv_report
 * in sfc but without its silent 5x re-poll. */
static bool isp_recv(device_t *dev, uint8_t cmd, uint8_t *resp) {
  uint8_t buf[REPORT_SIZE + 1];
  int res = -1;
  mem_zero(resp, REPORT_SIZE);
  for (unsigned attempt = 0;; attempt++) {
    mem_zero(buf, sizeof(buf)); /* buf[0] = report ID 0, as in hid_recv_report */
    res = usb_device_read(dev->handle, buf, sizeof(buf));
    if (res >= 0 || attempt >= g.read_retries)
      break;
    flog("RX read error (attempt %u): %s; re-reading GET_REPORT only", attempt + 1u,
         usb_device_error(dev->handle));
    (void)usleep(100000);
  }
  if (res < 0) {
    say("  ! USB read error after cmd 0x%02x: %s", cmd, usb_device_error(dev->handle));
    return false;
  }
  memcpy(resp, buf + 1, REPORT_SIZE);
  trace64("RX", "reply", resp);
  if (res != (int)sizeof(buf)) {
    say("  ! invalid reply length %d (expected %zu) after cmd 0x%02x", res, sizeof(buf), cmd);
    say_hex64("  raw reply", resp);
    return false;
  }
  uint32_t echo = mem_read_u32_le(resp, 0);
  uint32_t status = mem_read_u32_le(resp, 4);
  if (echo != CMD_VERIFY(cmd)) {
    say("  ! wrong command echo 0x%08x (expected 0x%08x) after cmd 0x%02x", echo,
        (unsigned)CMD_VERIFY(cmd), cmd);
    say_hex64("  raw reply", resp);
    return false;
  }
  if (status != CMD_ACK) {
    say("  ! missing ACK: status 0x%08x (expected 0x%08x) after cmd 0x%02x", status,
        (unsigned)CMD_ACK, cmd);
    say_hex64("  raw reply", resp);
    return false;
  }
  return true;
}

static bool isp_xfer(device_t *dev, const uint8_t *req, uint8_t *resp) {
  if (!isp_send_cmd(dev, req))
    return false;
  return isp_recv(dev, req[0], resp);
}

static bool isp_get_version(device_t *dev, uint8_t *resp) {
  uint8_t req[REPORT_SIZE];
  req_init(req, CMD_GET_FW_VERSION);
  mem_write_u16_le(req + 4, dev->code_option); /* 0, as in sfc 3.1.0 */
  return isp_xfer(dev, req, resp);
}

static bool isp_get_checksum(device_t *dev, uint16_t *cks, uint32_t *raw32) {
  uint8_t req[REPORT_SIZE], resp[REPORT_SIZE];
  req_init(req, CMD_GET_CHECKSUM);
  if (!isp_xfer(dev, req, resp))
    return false;
  *cks = mem_read_u16_le(resp, 8);
  if (raw32)
    *raw32 = mem_read_u32_le(resp, 8);
  return true;
}

typedef enum { CK_OK, CK_IO, CK_UNSTABLE } ck_t;

/* Two CMD 6 reads a moment apart; they must agree. */
static ck_t checksum_twice(device_t *dev, uint16_t *c, uint32_t *raw1) {
  uint16_t a = 0, b = 0;
  if (!isp_get_checksum(dev, &a, raw1))
    return CK_IO;
  (void)usleep(REREAD_GAP_US);
  if (!isp_get_checksum(dev, &b, NULL))
    return CK_IO;
  if (a != b) {
    say("  ! checksum not stable between two reads: 0x%04x then 0x%04x", a, b);
    return CK_UNSTABLE;
  }
  *c = a;
  return CK_OK;
}

/* CMD 5 for exactly ONE 64-byte page.  Wire format identical to flash_program()
 * in sfc (see the byte-for-byte note in the report):
 *   header : [0]=05 [1..2]=AA 55 [3]=00 [4..7]=u32le byte offset
 *            [8..11]=u32le chunk count (= ceil(size/64) = 1) rest 0
 *   data   : hid_send_payload(data, 64, 1, 1) -> 00 + 64 bytes
 *   reply 1: ack for the header; reply 2: completion (+60..63 = last 4 data
 *            bytes, +8 = checksum field).
 * Sets g.wrote before the first byte goes out. Never retried. */
static bool isp_program_page(device_t *dev, unsigned page, const uint8_t *data,
                             uint8_t *completion) {
  if (page >= TOTAL_PAGES)
    return false;
  uint8_t req[REPORT_SIZE];
  const size_t size = PAGE_BYTES;
  const uint32_t chunks = (uint32_t)((size + REPORT_SIZE - 1u) / REPORT_SIZE);
  req_init(req, CMD_ENABLE_PROGRAM);
  mem_write_u32_le(req + 4, page * PAGE_BYTES);
  mem_write_u32_le(req + 8, chunks);

  g.wrote = true;
  g.cmd5_sent++;
  flog("CMD5 page=%u offset=0x%04x chunks=%u", page, page * PAGE_BYTES, (unsigned)chunks);
  if (!isp_xfer(dev, req, completion))
    return false;

  trace64("TX", "CMD5-data", data);
  if (!hid_send_payload(dev->handle, data, PAGE_BYTES, 1, 1)) {
    say("  ! USB send of the data report failed: %s", usb_device_error(dev->handle));
    return false;
  }

  if (!isp_recv(dev, CMD_ENABLE_PROGRAM, completion)) {
    say("  ! no valid completion report after programming page %u", page);
    return false;
  }
  uint32_t want = mem_read_u32_le(data, LAST_CHUNK_OFF);
  uint32_t got = mem_read_u32_le(completion, LAST_CHUNK_OFF);
  if (want != got) {
    say("  ! last-chunk echo mismatch: device 0x%08x, sent 0x%08x", got, want);
    say_hex64("  raw completion", completion);
    return false;
  }
  return true;
}

/* ------------------------------------------------------------------------ */
/* Session setup and shared checks                                           */
/* ------------------------------------------------------------------------ */

static void print_fw_info(const device_t *dev, const uint8_t *fw) {
  uint16_t cs = mem_read_u16_le(fw, 14);
  say("  chip           : %s (family byte[8]=%u, id byte[9]=%u, byte[10]=0x%02x, "
      "rev byte[11]=%u)",
      chip_display_name(dev), fw[8], fw[9], fw[10], fw[11]);
  say("  bytes[12..13]  : %02x %02x", fw[12], fw[13]);
  say("  CS word        : bytes[14..15] = %02x %02x -> 0x%04x -> %s", fw[14], fw[15], cs,
      cs_text(cs));
  say("  rom (sfc table): %u KB, %u pages, blank checksum 0x%04x", dev->rom_size_kb,
      dev->rom_pages, dev->blank_checksum);
}

static bool open_and_identify(device_t *dev, const opts_t *o, uint8_t *fw,
                              bool require_24xb) {
  memset(dev, 0, sizeof(*dev));
  if (!device_open(dev, o->vid, o->pid))
    return false;
  if (!isp_get_version(dev, fw)) {
    device_close(dev);
    return false;
  }
  if (!chip_identify(dev, fw)) {
    say("  ! chip_identify failed");
    say_hex64("  raw GET_FW_VERSION reply", fw);
    device_close(dev);
    return false;
  }
  if (require_24xb &&
      !(dev->chip_family == CHIP_SN32F240B && dev->rom_pages == TOTAL_PAGES)) {
    say("  ! REFUSING: this tool only writes SN32F24xB (1024 pages of 64 bytes); "
        "detected %s",
        chip_display_name(dev));
    device_close(dev);
    return false;
  }
  return true;
}

static bool cs_gate(const opts_t *o, const uint8_t *fw) {
  uint16_t cs = mem_read_u16_le(fw, 14);
  if (cs_value_to_level(cs) == 0 || o->allow_cs_nonzero)
    return true;
  say("  ! REFUSING: code-security word 0x%04x (%s) is not CS0. sfc would send "
      "CMD 3 here, which this tool never does (lowering CS mass-erases the "
      "ROM); CMD 5 on a protected chip is untested. Re-run with "
      "--allow-cs-nonzero only if you accept that.",
      cs, cs_text(cs));
  return false;
}

/* Two stable reads; must equal --expect-checksum when given; for the write
 * modes it must not look blank (blank signatures would be ambiguous). */
static int preflight_checksum(device_t *dev, const opts_t *o, bool refuse_blank,
                              uint16_t *c0) {
  uint16_t a = 0;
  uint32_t raw = 0;
  ck_t k = checksum_twice(dev, &a, &raw);
  if (k != CK_OK)
    return RC_PRE;
  say("  checksum (2 reads agree): 0x%04x (raw u32 at +8: 0x%08x)", a, raw);
  if (o->have_expect && a != o->expect) {
    say("  ! REFUSING: checksum 0x%04x differs from --expect-checksum 0x%04x "
        "(different device or state changed)",
        a, o->expect);
    return RC_PRE;
  }
  if (refuse_blank && is_blank_candidate(a)) {
    say("  ! REFUSING: initial checksum 0x%04x looks like a blank ROM; the "
        "mass-erase signature would be ambiguous",
        a);
    return RC_PRE;
  }
  *c0 = a;
  return RC_OK;
}

/* After ONE page write: could the ROM have been (mass-)erased as a side
 * effect?  Whole-ROM checksum signatures:
 *   0x0000 / 0x8000            all-0x00 / all-0xFF ROM
 *   S  or  S + 0x8020          everything blank except the page just written
 *                              (the failure mode the two lines above can not
 *                              see: erase-all + program-this-page)          */
static const char *mass_erase_signature(uint16_t after, uint16_t page_sum) {
  if (after == 0x0000u)
    return "checksum 0x0000 (all-0x00 ROM)";
  if (after == 0x8000u)
    return "checksum 0x8000 (all-0xFF ROM)";
  if (after == page_sum)
    return "checksum equals the written page's word sum alone (rest of ROM = 0x00)";
  if (after == (uint16_t)(page_sum + REST_BLANK_FF_SUM))
    return "checksum equals the written page + a blank (0xFF) rest of ROM";
  return NULL;
}

typedef struct {
  uint16_t after;      /* ROM checksum after the write (two reads agree) */
  uint16_t page_sum;   /* sum16LE of the 64 bytes written                */
  uint16_t comp_field; /* completion report, u16 at +8                   */
} pw_t;

/* write one page, settle, read the checksum twice, run the mass-erase check.
 * Returns RC_OK or the exit code that applies. */
static int page_write(device_t *dev, unsigned page, const uint8_t *data, pw_t *r) {
  uint8_t completion[REPORT_SIZE];
  r->page_sum = sum16le(data, PAGE_BYTES);
  if (g.log_err) {
    fprintf(stderr, "  ! the session log can no longer be written; refusing to send "
                    "another write (no log, no write)\n");
    return g.wrote ? RC_FAIL_WRITE : RC_PRE;
  }
  if (!isp_program_page(dev, page, data, completion))
    return RC_FAIL_WRITE;
  r->comp_field = mem_read_u16_le(completion, 8);
  settle();
  ck_t k = checksum_twice(dev, &r->after, NULL);
  if (k == CK_IO)
    return RC_FAIL_WRITE;
  if (k == CK_UNSTABLE)
    return RC_MODEL;
  flog("COMPLETION page=%u field=0x%04x page_word_sum=0x%04x rom_checksum_after=0x%04x "
       "field==page_sum:%s field==rom:%s",
       page, r->comp_field, r->page_sum, r->after,
       r->comp_field == r->page_sum ? "yes" : "no",
       r->comp_field == r->after ? "yes" : "no");
  const char *why = mass_erase_signature(r->after, r->page_sum);
  if (why) {
    say("!!! MASS-ERASE SIGNATURE after the single-page write of page %u: %s. STOP.", page,
        why);
    return RC_MASS;
  }
  return RC_OK;
}

static void stopped_msg(int rc) {
  if (rc == RC_OK)
    return;
  if (g.wrote)
    say("STOPPED (exit %d): a CMD 5 was sent, so the flash state is UNCERTAIN. "
        "Send nothing else. Re-enter the ISP (unplug, hold BOOT low, replug), run "
        "'info --save' and compare its checksum with the log.",
        rc);
  else
    say("STOPPED (exit %d) before any CMD 5 was sent: flash untouched.", rc);
}

/* ------------------------------------------------------------------------ */
/* info                                                                      */
/* ------------------------------------------------------------------------ */

static void fprint_hex64(FILE *f, const uint8_t *b) {
  for (size_t row = 0; row < REPORT_SIZE; row += 16) {
    char h[33];
    hex_str(b + row, 16, h, sizeof(h));
    (void)fprintf(f, "  %02zx: %.8s %.8s %.8s %.8s\n", row, h, h + 8, h + 16, h + 24);
  }
}

static int run_info(const opts_t *o) {
  device_t dev;
  uint8_t fw1[REPORT_SIZE], fw2[REPORT_SIZE];
  uint16_t c1 = 0, c2 = 0;
  uint32_t r1 = 0, r2 = 0;
  int rc = RC_PRE;
  bool replies_same = false, stable = false, have_all = false;
  FILE *sf = NULL;
  const char *save_path = o->save_path ? o->save_path : DEFAULT_SAVE_PATH;

  if (o->save) {
    sf = fopen(save_path, "a"); /* append: earlier evidence is never clobbered */
    if (!sf) {
      say("  ! cannot open %s for appending; nothing was sent", save_path);
      return RC_PRE;
    }
  }
  if (!open_and_identify(&dev, o, fw1, false)) {
    if (sf)
      (void)fclose(sf);
    return RC_PRE;
  }
  print_fw_info(&dev, fw1);
  if (!isp_get_checksum(&dev, &c1, &r1))
    goto out;
  settle();
  if (!isp_get_version(&dev, fw2))
    goto out;
  if (!isp_get_checksum(&dev, &c2, &r2))
    goto out;
  have_all = true;

  replies_same = memcmp(fw1, fw2, REPORT_SIZE) == 0;
  stable = c1 == c2;
  say("  checksum read 1: 0x%04x (raw u32 at +8: 0x%08x)", c1, r1);
  say("  checksum read 2: 0x%04x (raw u32 at +8: 0x%08x)", c2, r2);
  say("  GET_FW_VERSION replies identical: %s", replies_same ? "yes" : "NO");
  say_hex64("  raw GET_FW_VERSION reply 1", fw1);
  say_hex64("  raw GET_FW_VERSION reply 2", fw2);
  if (!stable)
    say("  ! checksum not stable between the two reads");
  if (!replies_same)
    say("  ! the two GET_FW_VERSION replies differ");
  rc = (stable && replies_same) ? RC_OK : RC_PRE;
  {
    uint16_t cs = mem_read_u16_le(fw1, 14);
    say("RESULT info: chip=%s pages=%u cs_word=0x%04x cs=%s checksum=0x%04x stable=%s "
        "fw_replies_identical=%s state=%s",
        chip_display_name(&dev), dev.rom_pages, cs, cs_text(cs), c1,
        stable ? "yes" : "NO", replies_same ? "yes" : "NO",
        is_blank_candidate(c1) ? "blank?" : "programmed/non-blank");
  }

out:
  if (sf) {
    char ts[40];
    utc_now(ts, sizeof(ts), false);
    uint16_t cs = mem_read_u16_le(fw1, 14);
    (void)fprintf(sf, "==== pagescan info record ====\n");
    (void)fprintf(sf, "utc: %s\n", ts);
    (void)fprintf(sf, "usb: %04x:%04x\n", dev.vid, dev.pid);
    (void)fprintf(sf, "chip: %s\n", chip_display_name(&dev));
    (void)fprintf(sf, "pages: %u (%u KB, sfc table)\n", dev.rom_pages, dev.rom_size_kb);
    (void)fprintf(sf, "cs_word: 0x%04x (bytes[14..15] = %02x %02x) %s\n", cs, fw1[14],
                  fw1[15], cs_text(cs));
    if (have_all) {
      (void)fprintf(sf, "checksum_1: 0x%04x (raw u32 at +8: 0x%08x)\n", c1, r1);
      (void)fprintf(sf, "checksum_2: 0x%04x (raw u32 at +8: 0x%08x)\n", c2, r2);
      (void)fprintf(sf, "checksum_stable: %s\n", stable ? "yes" : "NO");
      (void)fprintf(sf, "fw_replies_identical: %s\n", replies_same ? "yes" : "NO");
    } else {
      (void)fprintf(sf, "status: INCOMPLETE (a read failed)\n");
    }
    (void)fprintf(sf, "get_fw_version_reply_1:\n");
    fprint_hex64(sf, fw1);
    if (have_all) {
      (void)fprintf(sf, "get_fw_version_reply_2:\n");
      fprint_hex64(sf, fw2);
    }
    (void)fprintf(sf, "status: %s\n", rc == RC_OK ? "OK" : "ANOMALY");
    (void)fprintf(sf, "\n");
    if (fclose(sf) != 0) {
      say("  ! writing %s failed", save_path);
      if (rc == RC_OK)
        rc = RC_PRE;
    } else {
      say("saved: %s", save_path);
    }
  }
  device_close(&dev);
  return rc;
}

/* ------------------------------------------------------------------------ */
/* user-mode                                                                 */
/* ------------------------------------------------------------------------ */

static int run_user_mode(const opts_t *o) {
  device_t dev;
  uint8_t fw[REPORT_SIZE];
  memset(&dev, 0, sizeof(dev));
  if (!device_open(&dev, o->vid, o->pid))
    return RC_PRE;
  if (!isp_get_version(&dev, fw))
    say("  (GET_FW_VERSION failed; sending CMD 7 anyway, like sfc -u)");
  int rc = device_reboot_to_user_mode(&dev) ? RC_OK : RC_PRE;
  say("RESULT user-mode: CMD 7 %s. The chip only leaves the ISP if the BOOT pad is no "
      "longer held low at that reset.",
      rc == RC_OK ? "sent" : "FAILED");
  device_close(&dev);
  return rc;
}

/* ------------------------------------------------------------------------ */
/* validate                                                                  */
/* ------------------------------------------------------------------------ */

static int run_validate(const opts_t *o) {
  device_t dev;
  uint8_t fw[REPORT_SIZE];
  uint8_t X[PAGE_BYTES], P[PAGE_BYTES];
  uint16_t c0 = 0;
  pw_t w1, w2, w3;
  int rc = RC_PRE;
  const char *neighbor = "off";

  mem_zero(X, sizeof(X));
  X[62] = 0xAA;
  X[63] = 0x55;
  memset(P, 0xA5, sizeof(P));
  const uint16_t sx = sum16le(X, PAGE_BYTES), sp = sum16le(P, PAGE_BYTES);
  const uint16_t expect_d = (uint16_t)(sp - sx);
  const unsigned page = o->page;

  if (!open_and_identify(&dev, o, fw, true))
    return RC_PRE;
  print_fw_info(&dev, fw);
  if (!cs_gate(o, fw))
    goto out;
  if ((rc = preflight_checksum(&dev, o, true, &c0)) != RC_OK)
    goto out;

  say("validate page %u (0x%04x..0x%04x): X = 62x00 + AA 55 (word sum 0x%04x), "
      "P = 64x A5 (word sum 0x%04x), expected c2-c1 = 0x%04x",
      page, page * PAGE_BYTES, page * PAGE_BYTES + PAGE_BYTES - 1u, sx, sp, expect_d);
  say("c0 (before)            = 0x%04x", c0);

  say("step 1/3: write X");
  if ((rc = page_write(&dev, page, X, &w1)) != RC_OK)
    goto out;
  say("c1 (after X)           = 0x%04x  (c1-c0 = 0x%04x; completion field 0x%04x)", w1.after,
      (uint16_t)(w1.after - c0), w1.comp_field);
  /* fingerprint of the page that was there before, valid iff the model holds */
  uint16_t old_sum = (uint16_t)(sx - (uint16_t)(w1.after - c0));
  say("fingerprint            : word sum of the ORIGINAL page %u = 0x%04x (if the "
      "write replaced exactly this page)",
      page, old_sum);
  if (w1.after == c0)
    say("note                   : c1 == c0, i.e. the page already held a block with the "
        "same word sum as X (the original content may have been X itself)");
  if (g_stop) {
    say("INTERRUPTED after step 1 (page %u holds X)", page);
    rc = RC_FAIL_WRITE;
    goto out;
  }

  say("step 2/3: write P");
  if ((rc = page_write(&dev, page, P, &w2)) != RC_OK)
    goto out;
  uint16_t d12 = (uint16_t)(w2.after - w1.after);
  say("c2 (after P)           = 0x%04x  (c2-c1 = 0x%04x, expected 0x%04x; completion "
      "field 0x%04x)",
      w2.after, d12, expect_d, w2.comp_field);
  if (d12 != expect_d) {
    say("!!! MODEL VIOLATION: (c2-c1) != sum16LE(P)-sum16LE(X). The write path is NOT a "
        "plain 64-byte overwrite (AND/OR-style programming, no per-page erase, or "
        "more than one page affected). Nothing was compensated. Page %u now holds an "
        "unknown mixture. STOP.",
        page);
    rc = RC_MODEL;
    goto out;
  }

  if (g_stop) {
    say("INTERRUPTED after step 2 (page %u holds P)", page);
    rc = RC_FAIL_WRITE;
    goto out;
  }
  say("step 3/3: write X again");
  if ((rc = page_write(&dev, page, X, &w3)) != RC_OK)
    goto out;
  say("c3 (after X again)     = 0x%04x  (expected c1 = 0x%04x; completion field 0x%04x)",
      w3.after, w1.after, w3.comp_field);
  if (w3.after != w1.after) {
    say("!!! MODEL VIOLATION: c3 != c1. Rewriting X after P did not restore the "
        "checksum: the write path is NOT a plain overwrite. Nothing was compensated. "
        "STOP.");
    rc = RC_MODEL;
    goto out;
  }

  if (o->probe_neighbor) {
    uint8_t Y[PAGE_BYTES];
    memset(Y, 0x5A, sizeof(Y));
    pw_t w4, w5;
    say("step 4/5: write Y (64x 5A) to the lower neighbour, page %u", page - 1u);
    if ((rc = page_write(&dev, page - 1u, Y, &w4)) != RC_OK)
      goto out;
    say("c4 (after Y on %u)     = 0x%04x", page - 1u, w4.after);
    say("step 5/5: write X to page %u again", page);
    if ((rc = page_write(&dev, page, X, &w5)) != RC_OK)
      goto out;
    say("c5 (after X again)     = 0x%04x  (expected c4 = 0x%04x)", w5.after, w4.after);
    if (w5.after != w4.after) {
      say("!!! MODEL VIOLATION: rewriting page %u with identical bytes changed the "
          "checksum: the ROM erased/changed more than the single page (sector-granular "
          "erase?). Nothing was compensated. STOP.",
          page);
      rc = RC_MODEL;
      goto out;
    }
    neighbor = "OK";
  }
  say("completion checksum field vs page word sum: X=%s P=%s; vs ROM checksum: X=%s P=%s",
      w1.comp_field == w1.page_sum ? "equal" : "different",
      w2.comp_field == w2.page_sum ? "equal" : "different",
      w1.comp_field == w1.after ? "equal" : "different",
      w2.comp_field == w2.after ? "equal" : "different");
  say("RESULT validate: OK page=%u c0=0x%04x c1=0x%04x c2=0x%04x c3=0x%04x d12=0x%04x "
      "expected_d12=0x%04x old_page_sum=0x%04x final_page_content=X neighbor_probe=%s",
      page, c0, w1.after, w2.after, w3.after, d12, expect_d, old_sum, neighbor);
  say("NOTE: page %u now holds X (62x00 + AA 55), NOT its original content.", page);
  if (o->probe_neighbor)
    say("NOTE: page %u now holds Y (64x 5A), NOT its original content.", page - 1u);
  rc = RC_OK;
out:
  stopped_msg(rc);
  if (rc != RC_OK)
    say("RESULT validate: FAILED exit=%d cmd5_sent=%u", rc, g.cmd5_sent);
  device_close(&dev);
  return rc;
}

/* ------------------------------------------------------------------------ */
/* write-file                                                                */
/* ------------------------------------------------------------------------ */

static uint8_t g_image[ROM_BYTES];

static bool load_image(const char *path) {
  struct stat st;
  if (stat(path, &st) != 0) {
    fprintf(stderr, "cannot stat %s\n", path);
    return false;
  }
  if (!S_ISREG(st.st_mode) || st.st_size != (off_t)ROM_BYTES) {
    fprintf(stderr, "%s must be a regular file of exactly %u bytes (is %lld)\n", path,
            ROM_BYTES, (long long)st.st_size);
    return false;
  }
  FILE *f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "cannot open %s\n", path);
    return false;
  }
  size_t n = fread(g_image, 1, ROM_BYTES, f);
  int extra = (n == ROM_BYTES) ? fgetc(f) : 0; /* must be EOF */
  (void)fclose(f);
  if (n != ROM_BYTES || extra != EOF) {
    fprintf(stderr, "short or long read of %s\n", path);
    return false;
  }
  return true;
}

static int run_write_file(const opts_t *o) {
  device_t dev;
  uint8_t fw[REPORT_SIZE];
  uint16_t c0 = 0, prev = 0, last_after = 0;
  int rc = RC_PRE;
  unsigned done = 0;
  const char *idem = "SKIPPED";
  const char *idem_first = "off";

  if (!open_and_identify(&dev, o, fw, true))
    return RC_PRE;
  print_fw_info(&dev, fw);
  if (!cs_gate(o, fw))
    goto out;
  if ((rc = preflight_checksum(&dev, o, true, &c0)) != RC_OK)
    goto out;
  prev = c0;
  last_after = c0;

  say("writing pages %u..%u ascending, one CMD 5 each (initial checksum 0x%04x)", o->start,
      o->end_excl - 1u, c0);
  for (unsigned page = o->start; page < o->end_excl; page++) {
    if (g_stop) {
      say("INTERRUPTED before page %u (pages %u..%u already written)", page, o->start,
          page - 1u);
      rc = g.wrote ? RC_FAIL_WRITE : RC_PRE;
      goto out;
    }
    pw_t w;
    const uint8_t *data = g_image + (size_t)page * PAGE_BYTES;
    if ((rc = page_write(&dev, page, data, &w)) != RC_OK)
      goto out;
    uint16_t delta = (uint16_t)(w.after - prev);
    say("PAGE %4u addr=0x%04x..0x%04x before=0x%04x after=0x%04x delta=0x%04x "
        "sum_new=0x%04x sum_old=0x%04x comp=0x%04x",
        page, page * PAGE_BYTES, page * PAGE_BYTES + PAGE_BYTES - 1u, prev, w.after, delta,
        w.page_sum, (uint16_t)(w.page_sum - delta), w.comp_field);
    log_sync();
    prev = w.after;
    last_after = w.after;
    done++;
  }

  if (IDEM_PAGE >= o->start && IDEM_PAGE < o->end_excl) {
    pw_t w;
    say("idempotence: rewriting page %u (0x%04x) once more with the same bytes", IDEM_PAGE,
        IDEM_PAGE * PAGE_BYTES);
    if ((rc = page_write(&dev, IDEM_PAGE, g_image + (size_t)IDEM_PAGE * PAGE_BYTES, &w)) !=
        RC_OK)
      goto out;
    say("PAGE %4u (rewrite) before=0x%04x after=0x%04x delta=0x%04x comp=0x%04x", IDEM_PAGE,
        last_after, w.after, (uint16_t)(w.after - last_after), w.comp_field);
    log_sync();
    if (w.after != last_after) {
      say("!!! MODEL VIOLATION: rewriting page %u with identical bytes changed the "
          "checksum (0x%04x -> 0x%04x). The write path is not idempotent / has a side "
          "effect on other pages. STOP.",
          IDEM_PAGE, last_after, w.after);
      idem = "FAILED";
      rc = RC_MODEL;
      goto out;
    }
    idem = "OK";
  } else {
    say("idempotence: SKIPPED (page %u is outside the written range)", IDEM_PAGE);
  }

  if (o->probe_first && o->start != IDEM_PAGE) {
    pw_t w;
    uint16_t ref = last_after;
    say("idempotence (extra): rewriting the first page %u (0x%04x) once more", o->start,
        o->start * PAGE_BYTES);
    if ((rc = page_write(&dev, o->start, g_image + (size_t)o->start * PAGE_BYTES, &w)) !=
        RC_OK)
      goto out;
    say("PAGE %4u (rewrite) before=0x%04x after=0x%04x delta=0x%04x comp=0x%04x", o->start, ref,
        w.after, (uint16_t)(w.after - ref), w.comp_field);
    log_sync();
    if (w.after != ref) {
      say("!!! MODEL VIOLATION: rewriting page %u with identical bytes changed the "
          "checksum (0x%04x -> 0x%04x): the ROM erases more than one page per CMD 5 "
          "(sector-granular erase?). Pages written earlier in this run are probably "
          "damaged. STOP.",
          o->start, ref, w.after);
      idem_first = "FAILED";
      rc = RC_MODEL;
      goto out;
    }
    idem_first = "OK";
    last_after = w.after;
  }

  {
    char hx[65];
    uint8_t d[32];
    sha256_buf(g_image + (size_t)o->start * PAGE_BYTES,
               (size_t)(o->end_excl - o->start) * PAGE_BYTES, d);
    hex_str(d, 32, hx, sizeof(hx));
    say("RESULT write-file: OK pages=%u..%u count=%u sha256_range=%s checksum_initial=0x%04x "
        "checksum_final=0x%04x total_delta=0x%04x idempotence_page=%u idempotence=%s "
        "idempotence_first_page=%s",
        o->start, o->end_excl - 1u, done, hx, c0, last_after, (uint16_t)(last_after - c0),
        IDEM_PAGE, idem, idem_first);
  }
  say("NOTE: the chip is still in the ISP; nothing sent CMD 7. Run 'user-mode' yourself "
      "when you want it to leave the ISP.");
  rc = RC_OK;
out:
  stopped_msg(rc);
  if (rc != RC_OK)
    say("RESULT write-file: FAILED exit=%d pages_done=%u cmd5_sent=%u idempotence=%s "
        "idempotence_first_page=%s",
        rc, done, g.cmd5_sent, idem, idem_first);
  device_close(&dev);
  return rc;
}

/* ------------------------------------------------------------------------ */
/* CLI                                                                       */
/* ------------------------------------------------------------------------ */

static const char *disabled_msg(void) {
  return "DISABLED by the review: the blank polarity of this chip is unresolved (most stock "
         "images pad with 0x00, and CMD 4 may mass-erase), so 'scan-top', 'erase-range' "
         "and 'selftest' refuse to run. Nothing was sent (USB was not opened).";
}

static bool is_disabled_mode(const char *s) {
  return strcmp(s, "scan-top") == 0 || strcmp(s, "erase-range") == 0 ||
         strcmp(s, "selftest") == 0;
}

static bool is_mode_word(const char *s) {
  return is_disabled_mode(s) || strcmp(s, "info") == 0 || strcmp(s, "validate") == 0 ||
         strcmp(s, "write-file") == 0 || strcmp(s, "user-mode") == 0;
}

static void usage(FILE *f, const char *prog) {
  (void)fprintf(
      f,
      "Usage: %s [options] MODE [args]\n"
      "\n"
      "Modes:\n"
      "  info [--save [FILE]]    read-only: CMD 1 x2 + CMD 6 x2 (must agree). With --save,\n"
      "                          append the raw replies + checksums + UTC time to FILE\n"
      "                          (default %s)\n"
      "  validate [PAGE]         write test on ONE page (default %u = 0xA3C0..0xA3FF): X,\n"
      "                          P, X with a checksum read after each. DESTROYS that page's\n"
      "                          content (left as X). Needs --yes.\n"
      "  write-file FILE START END_EXCL\n"
      "                          rewrite pages [START,END_EXCL) ascending, one CMD 5 each,\n"
      "                          bytes from FILE (exactly 65536 bytes) at the same offset.\n"
      "                          Pages %u..%u only (0x9000..0xA3FF). Intended run: 578 656.\n"
      "                          Needs --yes and --expect-checksum. Then page %u is\n"
      "                          rewritten once more and the checksum must not move.\n"
      "  user-mode               CMD 7 (return to user mode); flash is not modified\n"
      "  scan-top | erase-range | selftest\n"
      "                          DISABLED (blank polarity unresolved, CMD 4 may mass-erase)\n"
      "\n"
      "Options:\n"
      "  --vid-pid VID/PID       default 0c45/7040\n"
      "  --yes                   REQUIRED for validate / write-file; without it the plan is\n"
      "                          printed and USB is NOT opened\n"
      "  --expect-checksum 0xN   refuse unless the initial checksum equals this\n"
      "                          (REQUIRED for write-file)\n"
      "  --expect-range-sha256 H refuse unless sha256 of the bytes to write equals H\n"
      "  --log FILE              session log, appended (validate: %s;\n"
      "                          write-file: %s). No log, no write.\n"
      "  --delay SECONDS         countdown before the first write (default %u)\n"
      "  --settle-ms N           wait after a write before reading the checksum\n"
      "                          (default %u, %u..%u)\n"
      "  --read-retries N        re-issue a GET_REPORT up to N times after a USB READ error\n"
      "                          (0..5, default 0). Never re-sends anything. sfc itself\n"
      "                          re-polls 5 times.\n"
      "  --probe-lower-neighbor  validate: two extra steps: write a pattern Y to PAGE-1, then\n"
      "                          write X to PAGE again; the checksum must not move. Detects\n"
      "                          sector-granular erase. DESTROYS PAGE-1 (left as Y).\n"
      "  --probe-first-page      write-file: after the page-%u rewrite also rewrite START once\n"
      "                          more (page %u alone cannot see sector erase up to 2 KB)\n"
      "  --allow-other-page      validate: allow a page other than %u\n"
      "  --allow-other-range     write-file: allow pages outside %u..%u\n"
      "  --allow-cs-nonzero      write modes: proceed when the CS word is not CS0\n"
      "  --allow-other-id        accept a VID/PID other than 0c45/7040 (dangerous)\n"
      "  --debug                 sfc-level hex logging of every report on stderr\n"
      "  --help\n"
      "\n"
      "Never sent by this tool: CMD 3 (SET_ENCRYPTION_ALGO), CMD 4 (ENABLE_ERASE).\n"
      "Writes are never re-sent; the first anomaly stops the run.\n"
      "\n"
      "Exit codes:\n"
      "  0  OK            all requested work done, every check passed\n"
      "  1  PRECONDITION  failed before any CMD 5 was sent; flash untouched\n"
      "  2  USAGE         bad arguments / unreadable input file; nothing sent\n"
      "  3  REFUSED       safety gate hit (missing --yes/--expect-checksum, disabled mode,\n"
      "                   page/range gate, CS != 0, sha mismatch, no log); nothing sent\n"
      "  4  FAILED_WRITE  USB error / missing ACK / wrong echo / log error after a CMD 5\n"
      "                   was sent; flash state UNCERTAIN\n"
      "  5  MASS_ERASE    checksum 0x0000/0x8000 (or 'page alone') after a single-page write\n"
      "  6  MODEL         checksum model violated (validate mismatch, idempotence failure,\n"
      "                   unstable checksum after a write)\n",
      prog, DEFAULT_SAVE_PATH, VALIDATE_DEFAULT_PAGE, RANGE_LO, RANGE_HI_EXCL - 1u, IDEM_PAGE,
      DEFAULT_VALIDATE_LOG, DEFAULT_WRITE_LOG, DEFAULT_DELAY_S, SETTLE_DEFAULT_MS,
      SETTLE_MIN_MS, SETTLE_MAX_MS, IDEM_PAGE, IDEM_PAGE, VALIDATE_DEFAULT_PAGE, RANGE_LO,
      RANGE_HI_EXCL - 1u);
}

static bool need_value(int argc, int i, const char *name) {
  if (i + 1 >= argc) {
    fprintf(stderr, "option %s needs a value\n", name);
    return false;
  }
  return true;
}

/* returns RC_OK to continue, otherwise the exit code */
static int parse_args(int argc, char **argv, opts_t *o) {
  memset(o, 0, sizeof(*o));
  o->vid = DEFAULT_VID;
  o->pid = DEFAULT_PID;
  o->delay_s = DEFAULT_DELAY_S;
  o->settle_ms = SETTLE_DEFAULT_MS;
  const char *pos[4];
  int npos = 0;

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      usage(stdout, argv[0]);
      exit(0);
    }
  }
  for (int i = 1; i < argc; i++) {
    if (argv[i][0] != '-' && is_disabled_mode(argv[i])) {
      printf("%s\n", disabled_msg());
      printf("RESULT %s: REFUSED (disabled)\n", argv[i]);
      return RC_REFUSED;
    }
  }

  for (int i = 1; i < argc; i++) {
    const char *a = argv[i];
    unsigned tmp = 0;
    if (strcmp(a, "--yes") == 0) {
      o->yes = true;
    } else if (strcmp(a, "--allow-other-page") == 0) {
      o->allow_other_page = true;
    } else if (strcmp(a, "--allow-other-range") == 0) {
      o->allow_other_range = true;
    } else if (strcmp(a, "--allow-cs-nonzero") == 0) {
      o->allow_cs_nonzero = true;
    } else if (strcmp(a, "--probe-lower-neighbor") == 0) {
      o->probe_neighbor = true;
    } else if (strcmp(a, "--probe-first-page") == 0) {
      o->probe_first = true;
    } else if (strcmp(a, "--allow-other-id") == 0) {
      o->allow_other_id = true;
    } else if (strcmp(a, "--debug") == 0) {
      o->debug = true;
    } else if (strcmp(a, "--save") == 0) {
      o->save = true;
      if (i + 1 < argc && argv[i + 1][0] != '-' && !is_mode_word(argv[i + 1]))
        o->save_path = argv[++i];
    } else if (strcmp(a, "--log") == 0) {
      if (!need_value(argc, i, a))
        return RC_USAGE;
      o->log_path = argv[++i];
    } else if (strcmp(a, "--vid-pid") == 0) {
      if (!need_value(argc, i, a) || !parse_vidpid(argv[++i], &o->vid, &o->pid)) {
        fprintf(stderr, "bad --vid-pid (expected XXXX/XXXX)\n");
        return RC_USAGE;
      }
    } else if (strcmp(a, "--delay") == 0) {
      if (!need_value(argc, i, a) || !parse_uint(argv[++i], 600, &o->delay_s)) {
        fprintf(stderr, "bad --delay (0..600)\n");
        return RC_USAGE;
      }
    } else if (strcmp(a, "--settle-ms") == 0) {
      if (!need_value(argc, i, a) ||
          !parse_uint(argv[++i], SETTLE_MAX_MS, &o->settle_ms) || o->settle_ms < SETTLE_MIN_MS) {
        fprintf(stderr, "bad --settle-ms (%u..%u)\n", SETTLE_MIN_MS, SETTLE_MAX_MS);
        return RC_USAGE;
      }
    } else if (strcmp(a, "--read-retries") == 0) {
      if (!need_value(argc, i, a) || !parse_uint(argv[++i], 5, &o->read_retries)) {
        fprintf(stderr, "bad --read-retries (0..5)\n");
        return RC_USAGE;
      }
    } else if (strcmp(a, "--expect-checksum") == 0) {
      if (!need_value(argc, i, a) || !parse_uint(argv[++i], 0xFFFF, &tmp)) {
        fprintf(stderr, "bad --expect-checksum (0..0xFFFF)\n");
        return RC_USAGE;
      }
      o->have_expect = true;
      o->expect = (uint16_t)tmp;
    } else if (strcmp(a, "--expect-range-sha256") == 0) {
      if (!need_value(argc, i, a) || !parse_hex_bytes(argv[++i], o->range_sha, 32)) {
        fprintf(stderr, "bad --expect-range-sha256 (64 hex digits)\n");
        return RC_USAGE;
      }
      o->have_range_sha = true;
    } else if (a[0] == '-' && a[1] == '-') {
      fprintf(stderr, "unknown option %s\n", a);
      return RC_USAGE;
    } else {
      if (npos >= 4) {
        fprintf(stderr, "too many arguments\n");
        return RC_USAGE;
      }
      pos[npos++] = a;
    }
  }

  if (npos == 0) {
    fprintf(stderr, "missing MODE\n");
    return RC_USAGE;
  }
  const char *m = pos[0];
  if (strcmp(m, "info") == 0 && npos == 1) {
    o->mode = MODE_INFO;
  } else if (strcmp(m, "user-mode") == 0 && npos == 1) {
    o->mode = MODE_USER_MODE;
  } else if (strcmp(m, "validate") == 0 && (npos == 1 || npos == 2)) {
    o->mode = MODE_VALIDATE;
    o->page = VALIDATE_DEFAULT_PAGE;
    if (npos == 2 && !parse_uint(pos[1], TOTAL_PAGES - 1u, &o->page)) {
      fprintf(stderr, "PAGE must be an integer 0..%u\n", TOTAL_PAGES - 1u);
      return RC_USAGE;
    }
  } else if (strcmp(m, "write-file") == 0 && npos == 4) {
    o->mode = MODE_WRITE_FILE;
    o->file = pos[1];
    if (!parse_uint(pos[2], TOTAL_PAGES, &o->start) ||
        !parse_uint(pos[3], TOTAL_PAGES, &o->end_excl) || o->start >= o->end_excl) {
      fprintf(stderr, "need integers 0 <= START < END_EXCL <= %u\n", TOTAL_PAGES);
      return RC_USAGE;
    }
  } else {
    fprintf(stderr, "bad MODE or wrong number of arguments\n");
    return RC_USAGE;
  }

  if (o->save && o->mode != MODE_INFO) {
    fprintf(stderr, "--save only applies to 'info'\n");
    return RC_USAGE;
  }
  if (o->probe_neighbor && (o->mode != MODE_VALIDATE || o->page == 0)) {
    fprintf(stderr, "--probe-lower-neighbor only applies to 'validate' on a page > 0\n");
    return RC_USAGE;
  }
  if (o->probe_first && o->mode != MODE_WRITE_FILE) {
    fprintf(stderr, "--probe-first-page only applies to 'write-file'\n");
    return RC_USAGE;
  }
  if ((o->vid != DEFAULT_VID || o->pid != DEFAULT_PID) && !o->allow_other_id) {
    fprintf(stderr,
            "refusing VID/PID other than 0c45/7040 (the ISP ROM). The normal-mode "
            "keyboard (0c45:8006) speaks the OEM protocol, where bytes such as "
            "04 xx are configuration writes; these ISP commands could damage it. "
            "Add --allow-other-id to override.\n");
    return RC_REFUSED;
  }
  if (o->mode == MODE_VALIDATE && o->page != VALIDATE_DEFAULT_PAGE && !o->allow_other_page) {
    fprintf(stderr, "validate is restricted to page %u; add --allow-other-page for page %u\n",
            VALIDATE_DEFAULT_PAGE, o->page);
    return RC_REFUSED;
  }
  if (o->mode == MODE_WRITE_FILE && !o->allow_other_range &&
      (o->start < RANGE_LO || o->end_excl > RANGE_HI_EXCL)) {
    fprintf(stderr, "write-file is restricted to pages %u..%u (0x%04x..0x%04x); got %u..%u. "
                    "Add --allow-other-range to override.\n",
            RANGE_LO, RANGE_HI_EXCL - 1u, RANGE_LO * PAGE_BYTES, RANGE_HI_EXCL * PAGE_BYTES - 1u,
            o->start, o->end_excl - 1u);
    return RC_REFUSED;
  }
  if (!o->log_path) {
    if (o->mode == MODE_VALIDATE)
      o->log_path = DEFAULT_VALIDATE_LOG;
    else if (o->mode == MODE_WRITE_FILE)
      o->log_path = DEFAULT_WRITE_LOG;
  }
  return RC_OK;
}

static void print_plan(const opts_t *o, const char *whole_sha, const char *range_sha) {
  say("================ PLAN (nothing has been sent yet) ================");
  say("device : USB %04x:%04x (SONiX ISP ROM); write modes refuse any chip other than "
      "SN32F24xB (1024 pages x 64 B)",
      o->vid, o->pid);
  switch (o->mode) {
  case MODE_INFO:
    say("mode   : info (read-only)");
    say("sends  : CMD 1, CMD 6, CMD 1, CMD 6 (checksums and replies must agree)");
    say("changes: nothing%s%s", o->save ? "; appends a record to " : "",
        o->save ? (o->save_path ? o->save_path : DEFAULT_SAVE_PATH) : "");
    break;
  case MODE_USER_MODE:
    say("mode   : user-mode");
    say("sends  : CMD 1 (best effort), CMD 7 RETURN_USER_MODE");
    say("changes: no flash change; the chip resets. It stays in the ISP if the BOOT pad "
        "is still held low.");
    break;
  case MODE_VALIDATE:
    say("mode   : validate page %u (bytes 0x%04x..0x%04x)", o->page, o->page * PAGE_BYTES,
        o->page * PAGE_BYTES + PAGE_BYTES - 1u);
    say("sends  : CMD 1, CMD 6 x2; then CMD 5 (offset 0x%04x, 1 chunk) three times with "
        "X, P, X, and CMD 6 x2 after each; X = 62x00 + AA 55, P = 64x A5",
        o->page * PAGE_BYTES);
    say("checks : c2-c1 == sum16LE(P)-sum16LE(X) and c3 == c1; mass-erase signatures "
        "after every write; any mismatch stops the run");
    say("effect : DESTROYS the current content of page %u (64 bytes); it is left as X. "
        "The word sum of the old content is printed (c1-c0 fingerprint).",
        o->page);
    if (o->probe_neighbor)
      say("extra  : --probe-lower-neighbor: then CMD 5 Y (64x 5A) on page %u and X on page "
          "%u again; c5 must equal c4. DESTROYS page %u (left as Y).",
          o->page - 1u, o->page, o->page - 1u);
    say("log    : %s", o->log_path);
    break;
  case MODE_WRITE_FILE:
    say("mode   : write-file");
    say("file   : %s", o->file);
    say("sha256 : whole file  %s", whole_sha);
    say("sha256 : bytes to be written (file offset 0x%04x..0x%04x) %s", o->start * PAGE_BYTES,
        o->end_excl * PAGE_BYTES - 1u, range_sha);
    say("pages  : %u..%u (%u pages) = flash bytes 0x%04x..0x%04x", o->start, o->end_excl - 1u,
        o->end_excl - o->start, o->start * PAGE_BYTES, o->end_excl * PAGE_BYTES - 1u);
    say("sends  : CMD 1, CMD 6 x2 (must equal --expect-checksum%s); then for each page "
        "ascending: CMD 5 (offset page*64, 1 chunk) + 1 data report, wait, CMD 6 x2",
        o->have_expect ? "" : " [MISSING]");
    if (IDEM_PAGE >= o->start && IDEM_PAGE < o->end_excl)
      say("then   : rewrite page %u (0x%04x) once with the same bytes; checksum must not "
          "change",
          IDEM_PAGE, IDEM_PAGE * PAGE_BYTES);
    else
      say("then   : (idempotence page %u is outside the range: skipped)", IDEM_PAGE);
    if (o->probe_first && o->start != IDEM_PAGE)
      say("then   : --probe-first-page: rewrite page %u once more as well; checksum must "
          "not change",
          o->start);
    say("checks : mass-erase signatures after every page; first anomaly stops the run");
    say("effect : DESTROYS the old content of every listed page; the delta of each page is "
        "logged as the only fingerprint of what was there");
    say("log    : %s", o->log_path);
    break;
  case MODE_NONE:
    break;
  }
  say("never  : CMD 3 SET_ENCRYPTION_ALGO, CMD 4 ENABLE_ERASE, CMD 7 (except user-mode), "
      "any retry of a write");
  say("==================================================================");
}

static void countdown(unsigned s) {
  for (unsigned i = s; i > 0; i--) {
    if (g_stop)
      return;
    say("Starting in %u s (Ctrl-C aborts)...", i);
    (void)sleep(1);
  }
}

static bool open_log(const opts_t *o, int argc, char **argv) {
  g.log = fopen(o->log_path, "a");
  if (!g.log) {
    fprintf(stderr, "cannot open log %s for appending\n", o->log_path);
    return false;
  }
  char ts[40], cmdline[2048];
  size_t used = 0;
  cmdline[0] = '\0';
  for (int i = 0; i < argc && used + 2 < sizeof(cmdline); i++) {
    int n = snprintf(cmdline + used, sizeof(cmdline) - used, "%s%s", i ? " " : "", argv[i]);
    if (n < 0 || (size_t)n >= sizeof(cmdline) - used)
      break;
    used += (size_t)n;
  }
  utc_now(ts, sizeof(ts), false);
  flog("==== pagescan session start %s ====", ts);
  flog("tool: pagescan on sfc %s libusb backend, built %s %s", APP_VERSION, __DATE__, __TIME__);
  flog("argv: %s", cmdline);
  log_sync();
  return true;
}

int main(int argc, char **argv) {
  opts_t o;
  int prc = parse_args(argc, argv, &o);
  if (prc != RC_OK)
    return prc == RC_USAGE ? (usage(stderr, argv[0]), RC_USAGE) : prc;
  setvbuf(stdout, NULL, _IOLBF, 0);
  log_init(o.debug ? LOG_DEBUG : LOG_INFO);
  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  signal(SIGHUP, on_signal);
  g.read_retries = o.read_retries;
  g.settle_us = o.settle_ms * 1000u;

  const bool writes = o.mode == MODE_VALIDATE || o.mode == MODE_WRITE_FILE;
  char whole_sha[65] = "-", range_sha[65] = "-";
  uint8_t d[32] = {0}, range_d[32] = {0};

  if (writes && !sha256_selftest()) {
    fprintf(stderr, "internal error: SHA-256 self-test failed; refusing to run\n");
    return RC_REFUSED;
  }
  if (o.mode == MODE_WRITE_FILE) {
    if (!load_image(o.file))
      return RC_USAGE;
    sha256_buf(g_image, ROM_BYTES, d);
    hex_str(d, 32, whole_sha, sizeof(whole_sha));
    sha256_buf(g_image + (size_t)o.start * PAGE_BYTES,
               (size_t)(o.end_excl - o.start) * PAGE_BYTES, range_d);
    hex_str(range_d, 32, range_sha, sizeof(range_sha));
  }

  /* gates that need no hardware */
  const char *missing = NULL;
  if (writes && !o.yes)
    missing = "--yes";
  else if (o.mode == MODE_WRITE_FILE && !o.have_expect)
    missing = "--expect-checksum";
  const bool ready = writes && missing == NULL;
  bool sha_ok = true;
  if (ready && o.have_range_sha && o.mode == MODE_WRITE_FILE)
    sha_ok = memcmp(range_d, o.range_sha, 32) == 0;

  if ((ready && sha_ok) || (!writes && o.log_path)) {
    if (!open_log(&o, argc, argv)) {
      printf("REFUSING: no log, no write. Nothing was sent (USB was not opened).\n");
      return RC_REFUSED;
    }
  }

  print_plan(&o, whole_sha, range_sha);

  if (writes && missing) {
    say("REFUSING: this mode modifies flash and needs %s. Nothing was sent (USB was not "
        "opened). Re-run with the missing option to execute the plan above.",
        missing);
    return RC_REFUSED;
  }
  if (!sha_ok) {
    say("REFUSING: sha256 of the bytes to write differs from --expect-range-sha256. "
        "Nothing was sent (USB was not opened).");
    return RC_REFUSED;
  }

  if (writes) {
    countdown(o.delay_s);
    if (g_stop) {
      say("aborted before sending anything");
      return RC_PRE;
    }
  }

  int rc = RC_USAGE;
  switch (o.mode) {
  case MODE_INFO:
    rc = run_info(&o);
    break;
  case MODE_USER_MODE:
    rc = run_user_mode(&o);
    break;
  case MODE_VALIDATE:
    rc = run_validate(&o);
    break;
  case MODE_WRITE_FILE:
    rc = run_write_file(&o);
    break;
  case MODE_NONE:
    break;
  }
  if (g.log) {
    flog("==== pagescan session end exit=%d cmd5_sent=%u ====", rc, g.cmd5_sent);
    log_sync();
    if (fclose(g.log) != 0)
      g.log_err = true;
    g.log = NULL;
    if (g.log_err && rc == RC_OK) {
      fprintf(stderr, "WARNING: the session log is incomplete (write error); treating the "
                      "run as failed\n");
      rc = RC_FAIL_WRITE;
    }
  }
  return rc;
}
