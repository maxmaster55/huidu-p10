/* Huidu single-colour (HD-W2 class) wire protocol: pure encode/decode.
 * No I/O, no allocation. See docs/PROTOCOL.md for field provenance.
 * All integers on the wire are big-endian. */
#ifndef HUIDU_HD_PROTO_H
#define HUIDU_HD_PROTO_H

#include <stddef.h>
#include <stdint.h>
#include "huidu/hd_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HD_UDP_PORT        6101
#define HD_GUID_LEN        16
#define HD_REQ_OVERHEAD    30   /* "HT" header 27 + checksum 2 + 0xAA */
#define HD_REPLY_OVERHEAD  31
#define HD_MIN_RX_BUF      1024 /* LedArt receives into a 1024-byte buffer */

/* Command codes (docs/PROTOCOL.md section 4). */
enum {
    HD_CMD_FILE_START = 0x02,
    HD_CMD_FILE_DATA = 0x03,
    HD_CMD_FILE_END = 0x04,
    HD_CMD_SET_TIME_SWITCH = 0x0E,
    HD_CMD_SET_SCREEN_PARAMETER = 0x13,
    HD_CMD_SET_TIME = 0x14,
    HD_CMD_SET_LUMINANCE = 0x15,
    HD_CMD_REBOOT = 0x16,
    HD_CMD_GET_PARAMETERS = 0x1B,
    HD_CMD_SET_SPECIFIED_PARAM = 0x27
};

/* Reply status codes: 0 = success; others per docs/PROTOCOL.md 3.5. */
#define HD_STATUS_OK 0
#define HD_STATUS_SYSTEM_BUSY 3
#define HD_STATUS_SERIAL_NUMBER_ERROR 6 /* file upload: payload = LE u16 next chunk */
#define HD_STATUS_CHECKSUM_ERROR 10

/* ---- framing -------------------------------------------------------- */

/* Plain byte sum & 0xFFFF (this is the protocol's "checksum"; not a CRC). */
uint16_t hd_sum16(const uint8_t *p, size_t len);

/* Build an "HT" request into out. guid may be NULL (= all zero, discovery).
 * Returns total length, or HD_ERR_BUF / HD_ERR_ARG. */
int hd_build_request(uint8_t *out, size_t cap, uint8_t cmd, const uint8_t *guid,
                     uint32_t msg_id, const uint8_t *payload, size_t payload_len);
/* Same, with the payload given as two consecutive parts (header + data), so
 * big payloads need no extra copy buffer. */
int hd_build_request2(uint8_t *out, size_t cap, uint8_t cmd, const uint8_t *guid, uint32_t msg_id,
                      const uint8_t *p1, size_t n1, const uint8_t *p2, size_t n2);

typedef struct {
    uint8_t guid[HD_GUID_LEN];
    uint8_t cmd;
    uint8_t status;
    uint32_t msg_id;
    const uint8_t *payload; /* points into the buffer passed to hd_parse_reply */
    uint16_t payload_len;
    size_t frame_len;       /* bytes of the buffer the frame occupied */
} hd_reply_t;

/* Find and validate an "HR" frame in buf (scans for the marker, checks header
 * length, total length, trailer 0xAA and checksum). Returns HD_OK or HD_ERR_PROTO. */
int hd_parse_reply(const uint8_t *buf, size_t len, hd_reply_t *out);

/* ---- GUID ----------------------------------------------------------- */

/* Card-id nibble check from LedArt N3/l.b(). Returns 1 if valid. */
int hd_guid_valid(const uint8_t guid[HD_GUID_LEN]);
/* Model id encoded in the GUID (HD-W2 = 145). */
uint16_t hd_guid_model(const uint8_t guid[HD_GUID_LEN]);

/* ---- command payload builders (return length or <0) ------------------ */

/* GET_PARAMETERS selector: u16 header length (2 + n_masks) + mask bytes. */
int hd_pl_get_params(uint8_t *out, size_t cap, const uint8_t *masks, size_t n_masks);
/* Preset selectors from docs/PROTOCOL.md 5.2 (7 bytes each). */
extern const uint8_t HD_MASK_DISCOVERY[10]; /* payload used for broadcast search */
extern const uint8_t HD_MASK_BRIGHTNESS[7];
extern const uint8_t HD_MASK_SCREEN[7];

/* Fixed brightness, percent 0..100 (SET_LUMINANCE). 15-byte payload. */
int hd_pl_brightness(uint8_t *out, size_t cap, unsigned percent);
/* Percent <-> raw level mapping used by the app (raw 0..49). */
uint8_t hd_brightness_to_raw(unsigned percent);
unsigned hd_brightness_from_raw(unsigned raw);

/* SET_TIME with the local wall clock as Unix-style seconds (no DST). 14 bytes. */
int hd_pl_time(uint8_t *out, size_t cap, uint32_t local_epoch);
/* Convert a civil date/time to seconds since 1970-01-01 (no time zone). */
uint32_t hd_civil_to_epoch(unsigned year, unsigned month, unsigned day,
                           unsigned hour, unsigned min, unsigned sec);

/* Screen power via SET_SPECIFIED_PARAM (on: data 0, off: data 1). 9 bytes. */
int hd_pl_screen_power(uint8_t *out, size_t cap, int on);

/* SET_SCREEN_PARAMETER (66-byte "HS" block): logical size, fixed brightness
 * percent, colour mode (0 single, 1 dual, 2 RGB). Play mode / screen type 0
 * are INFERRED defaults. */
int hd_pl_screen_params(uint8_t *out, size_t cap, uint16_t width, uint16_t height,
                        unsigned brightness_percent, uint8_t color_mode);

/* File upload payloads (section 7.1). */
#define HD_CHUNK_SIZE 1000
int hd_pl_file_start(uint8_t *out, size_t cap, uint16_t file_id, uint16_t chunks);
int hd_pl_file_data_hdr(uint8_t *out, size_t cap, uint16_t file_id, uint16_t index); /* 5-byte header */
int hd_pl_file_end(uint8_t *out, size_t cap, uint16_t file_id);

/* REBOOT payload { 2, type }. UNVERIFIED: meaning of type values (254 = no reply). */
int hd_pl_reboot(uint8_t *out, size_t cap, uint8_t type);

/* ---- GET_PARAMETERS reply decoding ----------------------------------- */

/* Presence flags for hd_params_t. */
enum {
    HD_P_SIZE = 1u << 0,      /* width, height */
    HD_P_COLOR = 1u << 1,     /* color_mode, gray_mode */
    HD_P_MODEL = 1u << 2,     /* model (INFERRED on W2) */
    HD_P_FIRMWARE = 1u << 3,
    HD_P_NAME = 1u << 4,
    HD_P_NET = 1u << 5,       /* ip/mask/gw/mac */
    HD_P_BRIGHTNESS = 1u << 6,
    HD_P_CARD_ID = 1u << 7,
    HD_P_PROGRAMS = 1u << 8,
    HD_P_STATUS = 1u << 9
};

typedef struct {
    uint32_t present;            /* HD_P_* bitmask of valid fields */
    uint16_t width, height;
    uint8_t color_mode, gray_mode;
    uint16_t model;
    uint16_t program_count, current_program;
    uint8_t device_status;
    char firmware[33];           /* NUL-terminated */
    char name[73];
    char card_id[17];
    uint8_t ip[4], netmask[4], gateway[4], mac[6];
    uint8_t bright_mode;         /* 0 fixed, 1 auto, 2 by time */
    uint8_t bright_raw;          /* raw level slot 1 */
} hd_params_t;

/* Decode the payload of a GET_PARAMETERS reply. Unknown/unsized fields stop
 * decoding (fields already decoded stay valid). Returns HD_OK or HD_ERR_PROTO. */
int hd_parse_params(const uint8_t *payload, size_t len, hd_params_t *out);

#ifdef __cplusplus
}
#endif
#endif
