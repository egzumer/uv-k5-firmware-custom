#include "aprs_codec.h"
#include <string.h>

uint16_t APRS_FCS(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xffff;
    while (len--) {
        crc ^= *data++;
        for (unsigned i = 0; i < 8; ++i)
            crc = (uint16_t)((crc >> 1) ^ ((crc & 1) ? 0x8408 : 0));
    }
    return (uint16_t)~crc;
}
static bool callchar(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}
static bool address(uint8_t *out, const char *call, uint8_t ssid, bool last)
{
    size_t n = strlen(call);
    if (!n || n > 6 || ssid > 15) return false;
    for (size_t i = 0; i < 6; ++i) {
        if (i < n && !callchar(call[i])) return false;
        out[i] = (uint8_t)((i < n ? call[i] : ' ') << 1);
    }
    out[6] = (uint8_t)(0x60 | (ssid << 1) | last);
    return true;
}
size_t APRS_BuildMessage(uint8_t *out, size_t cap, const char *source,
                         uint8_t ssid, const char *recipient, const char *message)
{
    if (!out || !source || !recipient || !message) return 0;
    size_t r = strlen(recipient), m = strlen(message);
    if (!r || r > 9 || !m || m > 67 || cap < 29 + m) return 0;
    size_t call = 0;
    while (call < r && callchar(recipient[call])) ++call;
    if (!call || call > 6) return 0;
    if (call < r) {
        if (recipient[call] != '-' || r-call < 2 || r-call > 3) return 0;
        unsigned id = 0;
        for (size_t i = call+1; i < r; ++i) {
            if (recipient[i] < '0' || recipient[i] > '9') return 0;
            id = id*10 + (unsigned)(recipient[i]-'0');
        }
        if (!id || id > 15 || recipient[call+1] == '0') return 0;
    }
    for (size_t i = 0; i < m; ++i)
        if ((unsigned char)message[i] < 32 || (unsigned char)message[i] > 126) return 0;
    if (!address(out, "APRS", 0, false) || !address(out+7, source, ssid, true)) return 0;
    out[14]=3; out[15]=0xf0; out[16]=':';
    memset(out+17, ' ', 9);
    memcpy(out+17, recipient, r);
    out[26]=':';
    memcpy(out+27, message, m);
    uint16_t fcs=APRS_FCS(out, 27+m);
    out[27+m]=(uint8_t)fcs; out[28+m]=(uint8_t)(fcs>>8);
    return 29+m;
}
bool APRS_ValidUI(const uint8_t *frame, size_t len, size_t *info)
{
    if (!frame || len < 18 || len > APRS_FRAME_MAX) return false;
    uint16_t fcs=APRS_FCS(frame,len-2);
    if (frame[len-2] != (uint8_t)fcs || frame[len-1] != (uint8_t)(fcs>>8)) return false;
    size_t n=0;
    do {
        if (n+7 > len-4 || n >= 70) return false;
        for (size_t i=0;i<6;++i) if (frame[n+i]&1) return false;
        n+=7;
    } while (!(frame[n-1]&1));
    if (n<14 || frame[n]!=3 || frame[n+1]!=0xf0) return false;
    if (info) *info=n+2;
    return true;
}
bool APRS_SelfTest(void)
{
    uint8_t frame[APRS_FRAME_MAX];
    size_t info=0;
    if (APRS_FCS((const uint8_t *)"123456789",9)!=0x906e) return false;
    size_t n=APRS_BuildMessage(frame,sizeof(frame),"N0CALL",1,"N0CALL-2","HELLO");
    if (n!=34 || !APRS_ValidUI(frame,n,&info) || info!=16 ||
        memcmp(frame+info,":N0CALL-2 :HELLO",16)!=0) return false;
    frame[28]^=1;
    return !APRS_ValidUI(frame,n,0);
}

void APRS_RxReset(APRS_Rx *rx)
{
    memset(rx, 0, sizeof(*rx));
}
static void rx_data(APRS_Rx *rx, bool bit)
{
    if (!rx->active) return;
    if (bit) {
        if (++rx->ones > 5) { rx->active=false; return; }
    } else {
        if (rx->ones==5) { rx->ones=0; return; }
        rx->ones=0;
    }
    if (bit) rx->byte |= (uint8_t)(1u << rx->bits);
    if (++rx->bits==8) {
        if (rx->len==APRS_FRAME_MAX) { rx->active=false; return; }
        rx->frame[rx->len++]=rx->byte;
        rx->bits=rx->byte=0;
    }
}
bool APRS_RxBit(APRS_Rx *rx, bool level)
{
    if (rx->complete) { rx->len=0; rx->complete=false; }
    bool bit=(level==rx->previous);
    rx->previous=level;
    if (rx->count==8) rx_data(rx,rx->pending & 1);
    else ++rx->count;
    rx->pending=(uint8_t)((rx->pending>>1) | (bit ? 0x80 : 0));
    if (rx->count==8 && rx->pending==0x7e) {
        bool ok=rx->active && !rx->bits && APRS_ValidUI(rx->frame,rx->len,0);
        /* Preserve completed frame length until the next input. */
        rx->active=true;
        rx->count=rx->pending=rx->ones=rx->bits=rx->byte=0;
        if (!ok) rx->len=0;
        else rx->complete=true;
        return ok;
    }
    return false;
}

static bool test_bit(APRS_Rx *rx, bool *level, bool bit)
{
    if (!bit) *level=!*level;
    return APRS_RxBit(rx,*level);
}
static bool test_flag(APRS_Rx *rx, bool *level)
{
    bool ok=false;
    for (unsigned j=0;j<8;++j) ok=test_bit(rx,level,(0x7e>>j)&1) || ok;
    return ok;
}
bool APRS_RxSelfTest(void)
{
    APRS_Rx rx;
    uint8_t frame[APRS_FRAME_MAX];
    size_t n=APRS_BuildMessage(frame,sizeof(frame),"N0CALL",1,"N0CALL-2","HELLO~");
    bool level=false;
    APRS_RxReset(&rx);
    test_flag(&rx,&level);
    unsigned ones=0;
    for (size_t i=0;i<n;++i) for (unsigned j=0;j<8;++j) {
        bool bit=(frame[i]>>j)&1;
        if (test_bit(&rx,&level,bit)) return false;
        if (bit) {
            if (++ones==5) { test_bit(&rx,&level,false); ones=0; }
        } else ones=0;
    }
    return test_flag(&rx,&level) && rx.len==n && !memcmp(rx.frame,frame,n);
}
