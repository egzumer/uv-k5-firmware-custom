# Standalone APRS phase 1: offline codec

Default firmware is unchanged (`ENABLE_APRS=0`). No GPS or ESP32 is required. This milestone does not enable RF APRS reception/transmission, HDLC/NRZI, message UI, or acknowledgments.

## Host test

```sh
cc -std=c11 -Wall -Wextra -Werror app/aprs_codec.c tests/aprs_codec_test.c -o /tmp/aprs-test
/tmp/aprs-test
```

## Radio boot self-test (ARM toolchain required)

```sh
make clean
make ENABLE_APRS=1 ENABLE_UART=1
```

If flash budget is exceeded, clean and try `make ENABLE_APRS=1 ENABLE_SPECTRUM=0 ENABLE_FMRADIO=0`. No complete ARM build has been verified yet. Do not flash a failed or oversized build. Use the normal packed firmware flashing procedure and back up EEPROM/calibration first. Connect the programming cable in normal mode and monitor the UART at 38400 baud, 8N1, while powering on. Expect `APRS SELFTEST OK` or `APRS SELFTEST FAIL` immediately after version output. The test does not key PTT, change RF registers, or write EEPROM. The codec uses AX.25 UI frames with CRC-16/X-25; the receiver validates a bounded UI frame and returns its information offset. Next milestone: streaming HDLC/NRZI and BK4819 receive integration.
