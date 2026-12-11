/* Copyright 2023 Dual Tachyon
 * https://github.com/DualTachyon
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *     Unless required by applicable law or agreed to in writing, software
 *     distributed under the License is distributed on an "AS IS" BASIS,
 *     WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *     See the License for the specific language governing permissions and
 *     limitations under the License.
 */

#include <stdint.h>
#include <string.h>
#include <stdio.h>     // NULL

#ifdef ENABLE_AM_FIX
	#include "am_fix.h"
#endif

#include "audio.h"
#include "board.h"
#include "misc.h"
#include "radio.h"
#include "settings.h"
#include "version.h"

#include "app/app.h"
#ifdef ENABLE_APRS
#include "app/aprs_codec.h"
#endif
#include "app/dtmf.h"
#include "bsp/dp32g030/gpio.h"
#include "bsp/dp32g030/syscon.h"

#include "driver/backlight.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/system.h"
#include "driver/systick.h"
#ifdef ENABLE_UART
	#include "driver/uart.h"
#endif

#include "helper/battery.h"
#include "helper/boot.h"

#include "ui/lock.h"
#include "ui/welcome.h"
#include "ui/menu.h"
void _putchar(__attribute__((unused)) char c)
{

#ifdef ENABLE_UART
	UART_Send((uint8_t *)&c, 1);
#endif

}


#ifdef ENABLE_APRS_RX_TEST
/* RX register recipe adapted from bcanata/uv-k5-firmware-ta1js,
 * app/aprs_minimal.c (Apache-2.0). No TX or EEPROM writes in this mode. */
#define APRS_RX_IRQ (BK4819_REG_02_FSK_RX_SYNC | BK4819_REG_02_FSK_FIFO_ALMOST_FULL | BK4819_REG_02_FSK_RX_FINISHED)
static APRS_Rx aprs_rx;
static uint8_t aprs_capture[240];
static unsigned aprs_count;
static void aprs_arm(void)
{
    BK4819_WriteRegister(BK4819_REG_59, 0);
    BK4819_WriteRegister(BK4819_REG_70, 0x80e0);
    BK4819_WriteRegister(BK4819_REG_71, 22714);
    BK4819_WriteRegister(BK4819_REG_72, 12389);
    BK4819_WriteRegister(BK4819_REG_58, (1u<<13)|(7u<<10)|(3u<<8)|(3u<<6)|3u);
    BK4819_WriteRegister(BK4819_REG_5A, 0xfefe);
    BK4819_WriteRegister(BK4819_REG_5C, 0xaa30);
    BK4819_WriteRegister(BK4819_REG_5D, 239u<<8);
    BK4819_WriteRegister(BK4819_REG_5E, (64u<<3)|4u);
    BK4819_WriteRegister(BK4819_REG_3F, APRS_RX_IRQ);
    BK4819_WriteRegister(BK4819_REG_59, 0x4000);
    BK4819_WriteRegister(BK4819_REG_59, 0x1000);
    aprs_count=0;
}
static void aprs_drain(unsigned words)
{
    while (words--) {
        uint16_t w=BK4819_ReadRegister(BK4819_REG_5F);
        if (aprs_count<sizeof(aprs_capture)) aprs_capture[aprs_count++]=(uint8_t)w;
        if (aprs_count<sizeof(aprs_capture)) aprs_capture[aprs_count++]=(uint8_t)(w>>8);
    }
}
static void aprs_decode(void)
{
    APRS_RxReset(&aprs_rx);
    for (unsigned i=0;i<aprs_count;++i) {
        for (unsigned j=0;j<8;++j) {
            if (!APRS_RxBit(&aprs_rx,(aprs_capture[i]>>(7-j))&1)) continue;
            size_t info;
            if (!APRS_ValidUI(aprs_rx.frame,aprs_rx.len,&info)) continue;
            UART_Send("APRS RX ",8);
            for (unsigned k=7;k<13;++k) {
                char ch=(char)(aprs_rx.frame[k]>>1);
                if (ch!=' ') UART_Send(&ch,1);
            }
            unsigned ssid=(aprs_rx.frame[13]>>1)&15;
            char suffix[4]={'-', '1', (char)('0'+ssid%10), ':'};
            if (ssid>=10) UART_Send(suffix,3);
            else if (ssid) {suffix[1]=suffix[2];UART_Send(suffix,2);}
            UART_Send(": ",2);
            for (size_t k=info;k<aprs_rx.len-2;++k) {
                char ch=(char)aprs_rx.frame[k];
                if (ch<32 || ch>126) ch='.';
                UART_Send(&ch,1);
            }
            UART_Send("\r\n",2);
        }
    }
}
static void aprs_receive_test(void)
{
    /* Isolated test: fixed current RX VFO, no app/key/PTT processing. */
    AUDIO_AudioPathOff();
    if (gRxVfo->Modulation != MODULATION_FM) {
        UART_Send("APRS RX NEEDS FM\r\n",18);
        for (;;) SYSTEM_DelayMs(10);
    }
    UART_Send("APRS RX READY\r\n",15);
    aprs_arm();
    unsigned idle=0;
    bool capturing=false;
    for (;;) {
        if (BK4819_ReadRegister(BK4819_REG_0C)&1u) {
            BK4819_WriteRegister(BK4819_REG_02,0);
            uint16_t irq=BK4819_ReadRegister(BK4819_REG_02);
            if (irq & BK4819_REG_02_FSK_RX_SYNC) {
                capturing=true; idle=0; aprs_count=0;
            }
            if (irq & BK4819_REG_02_FSK_FIFO_ALMOST_FULL) {
                aprs_drain(4); idle=0; capturing=true;
            }
            if (irq & BK4819_REG_02_FSK_RX_FINISHED) {
                aprs_drain(8); aprs_decode(); aprs_arm(); capturing=false;
            }
        }
        if (capturing && ++idle>=1500) {
            aprs_drain(8); aprs_decode(); aprs_arm(); capturing=false;
        }
        SYSTEM_DelayMs(1);
    }
}
#endif

void Main(void)
{
	// Enable clock gating of blocks we need
	SYSCON_DEV_CLK_GATE = 0
		| SYSCON_DEV_CLK_GATE_GPIOA_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_GPIOB_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_GPIOC_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_UART1_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_SPI0_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_SARADC_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_CRC_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_AES_BITS_ENABLE
		| SYSCON_DEV_CLK_GATE_PWM_PLUS0_BITS_ENABLE;


	SYSTICK_Init();
	BOARD_Init();

	boot_counter_10ms = 250;   // 2.5 sec

#ifdef ENABLE_UART
	UART_Init();
	UART_Send(UART_Version, strlen(UART_Version));
#ifdef ENABLE_APRS
	const char *aprs_status = (APRS_SelfTest() && APRS_RxSelfTest()) ? "\r\nAPRS SELFTEST OK\r\n" : "\r\nAPRS SELFTEST FAIL\r\n";
	UART_Send((uint8_t *)aprs_status, strlen(aprs_status));
#endif
#endif

	// Not implementing authentic device checks

	memset(gDTMF_String, '-', sizeof(gDTMF_String));
	gDTMF_String[sizeof(gDTMF_String) - 1] = 0;

	BK4819_Init();

	BOARD_ADC_GetBatteryInfo(&gBatteryCurrentVoltage, &gBatteryCurrent);

	SETTINGS_InitEEPROM();
	SETTINGS_WriteBuildOptions();
	SETTINGS_LoadCalibration();

	RADIO_ConfigureChannel(0, VFO_CONFIGURE_RELOAD);
	RADIO_ConfigureChannel(1, VFO_CONFIGURE_RELOAD);

	RADIO_SelectVfos();

	RADIO_SetupRegisters(true);

	for (unsigned int i = 0; i < ARRAY_SIZE(gBatteryVoltages); i++)
		BOARD_ADC_GetBatteryInfo(&gBatteryVoltages[i], &gBatteryCurrent);

	BATTERY_GetReadings(false);

#ifdef ENABLE_AM_FIX
	AM_fix_init();
#endif

	const BOOT_Mode_t  BootMode = BOOT_GetMode();

	if (BootMode == BOOT_MODE_F_LOCK)
	{
		gF_LOCK = true;            // flag to say include the hidden menu items
	}

	// count the number of menu items
	gMenuListCount = 0;
	while (MenuList[gMenuListCount].name[0] != '\0') {
		if(!gF_LOCK && MenuList[gMenuListCount].menu_id == FIRST_HIDDEN_MENU_ITEM)
			break;

		gMenuListCount++;
	}

	// wait for user to release all butts before moving on
	if (!GPIO_CheckBit(&GPIOC->DATA, GPIOC_PIN_PTT) ||
	     KEYBOARD_Poll() != KEY_INVALID ||
		 BootMode != BOOT_MODE_NORMAL)
	{	// keys are pressed
		UI_DisplayReleaseKeys();
		BACKLIGHT_TurnOn();

		// 500ms
		for (int i = 0; i < 50;)
		{
			i = (GPIO_CheckBit(&GPIOC->DATA, GPIOC_PIN_PTT) && KEYBOARD_Poll() == KEY_INVALID) ? i + 1 : 0;
			SYSTEM_DelayMs(10);
		}
		gKeyReading0 = KEY_INVALID;
		gKeyReading1 = KEY_INVALID;
		gDebounceCounter = 0;
	}

	if (!gChargingWithTypeC && gBatteryDisplayLevel == 0)
	{
		FUNCTION_Select(FUNCTION_POWER_SAVE);

		if (gEeprom.BACKLIGHT_TIME < (ARRAY_SIZE(gSubMenu_BACKLIGHT) - 1)) // backlight is not set to be always on
			BACKLIGHT_TurnOff();	// turn the backlight OFF
		else
			BACKLIGHT_TurnOn();  	// turn the backlight ON

		gReducedService = true;
	}
	else
	{
		UI_DisplayWelcome();

		BACKLIGHT_TurnOn();

		if (gEeprom.POWER_ON_DISPLAY_MODE != POWER_ON_DISPLAY_MODE_NONE)
		{	// 2.55 second boot-up screen
			while (boot_counter_10ms > 0)
			{
				if (KEYBOARD_Poll() != KEY_INVALID)
				{	// halt boot beeps
					boot_counter_10ms = 0;
					break;
				}
#ifdef ENABLE_BOOT_BEEPS
				if ((boot_counter_10ms % 25) == 0)
					AUDIO_PlayBeep(BEEP_880HZ_40MS_OPTIONAL);
#endif
			}
		}

#ifdef ENABLE_PWRON_PASSWORD
		if (gEeprom.POWER_ON_PASSWORD < 1000000)
		{
			bIsInLockScreen = true;
			UI_DisplayLock();
			bIsInLockScreen = false;
		}
#endif

		BOOT_ProcessMode(BootMode);

		GPIO_ClearBit(&GPIOA->DATA, GPIOA_PIN_VOICE_0);

		gUpdateStatus = true;

#ifdef ENABLE_VOICE
		{
			uint8_t Channel;

			AUDIO_SetVoiceID(0, VOICE_ID_WELCOME);

			Channel = gEeprom.ScreenChannel[gEeprom.TX_VFO];
			if (IS_MR_CHANNEL(Channel))
			{
				AUDIO_SetVoiceID(1, VOICE_ID_CHANNEL_MODE);
				AUDIO_SetDigitVoice(2, Channel + 1);
			}
			else if (IS_FREQ_CHANNEL(Channel))
				AUDIO_SetVoiceID(1, VOICE_ID_FREQUENCY_MODE);

			AUDIO_PlaySingleVoice(0);
		}
#endif

#ifdef ENABLE_NOAA
		RADIO_ConfigureNOAA();
#endif
	}

#ifdef ENABLE_APRS_RX_TEST
	if (!gReducedService && BootMode == BOOT_MODE_NORMAL)
		aprs_receive_test();
#endif
	while (true) {
		APP_Update();

		if (gNextTimeslice) {

			APP_TimeSlice10ms();

			if (gNextTimeslice_500ms) {
				APP_TimeSlice500ms();
			}
		}
	}
}
