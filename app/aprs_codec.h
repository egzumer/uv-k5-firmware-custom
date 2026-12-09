#ifndef KERPZ_APRS_CODEC_H
#define KERPZ_APRS_CODEC_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
/* AX.25 UI frames include FCS, but not HDLC flags or bit stuffing. */
#define APRS_FRAME_MAX 128
uint16_t APRS_FCS(const uint8_t *data, size_t len);
size_t APRS_BuildMessage(uint8_t *out, size_t cap, const char *source,
                         uint8_t ssid, const char *recipient, const char *message);
bool APRS_ValidUI(const uint8_t *frame, size_t len, size_t *info);
bool APRS_SelfTest(void);
/* Streaming NRZI receiver. Feed one recovered modem level at a time.
 * A true return exposes a validated frame until the next input bit. */
typedef struct {
    uint8_t frame[APRS_FRAME_MAX];
    size_t len;
    uint8_t pending, count, previous, ones, bits, byte;
    bool active, complete;
} APRS_Rx;
void APRS_RxReset(APRS_Rx *rx);
bool APRS_RxBit(APRS_Rx *rx, bool level);
bool APRS_RxSelfTest(void);
#endif
