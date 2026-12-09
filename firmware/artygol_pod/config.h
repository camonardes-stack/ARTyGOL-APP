// ARTyGOL pod V1.9 - pines y parametros
// Pines tomados de la netlist V1.8/V1.9 (check_netlist.py) y de la tabla de
// asignacion del documento de revision electrica. Numero de pin del modulo
// ESP32-S3-WROOM-1 entre parentesis.
#pragma once

// GNSS u-blox MAX-M10S (UART1)
#define PIN_GNSS_RX      18   // (U1.11) GNSS_TX -> RX del ESP32
#define PIN_GNSS_TX      17   // (U1.10) GNSS_RX <- TX del ESP32
#define PIN_GNSS_PPS     21   // (U1.23) TIMEPULSE, solo entrada (no se usa aun)

// IMU BMI323 por SPI en IO10..IO13, INT1 en IO14 (U1.18..U1.22).
// El orden exacto CS/MOSI/SCK/MISO no esta confirmado: por defecto se usa el
// FSPI estandar del ESP32-S3 y, si el chip no responde, el firmware prueba
// las otras combinaciones de esos 4 pines y usa la que lea CHIP_ID = 0x43.
#define PIN_IMU_CS       10
#define PIN_IMU_MOSI     11
#define PIN_IMU_SCK      12
#define PIN_IMU_MISO     13
#define PIN_IMU_INT1     14   // no se usa (se lee por sondeo a 200 Hz)

// Energia
#define PIN_LED          38   // (U1.31) WS2812B
#define PIN_PWR_OFF       7   // (U1.7)  CLEAR del MAX16054: HIGH = apagar el pod
#define PIN_VBAT          1   // (U1.39) VBAT/2 (divisor 1M/1M), ADC1_CH0
#define PIN_CHG_STAT      4   // (U1.4)  BQ24074 CHG#: LOW = cargando
#define PIN_PGOOD         5   // (U1.5)  BQ24074 PGOOD#: LOW = hay USB

// Parametros
#define FW_VERSION        "1.0"
#define GNSS_BAUD         115200
#define GNSS_RATE_MS      100      // 10 Hz
#define IMU_PERIOD_MS     5        // 200 Hz
#define REC_FLUSH_EVERY   10       // registros (1 s) entre escrituras a flash
#define MIN_SESSION_REC   600      // sesiones de menos de 60 s se descartan
#define FREE_MARGIN       1300000  // bytes libres para empezar una sesion (~1 h 45 min)
#define VBAT_OFF_MV       3300     // bajo esto (sin USB) el pod se apaga solo
#define VBAT_LOW_MV       3500     // aviso de bateria baja (LED rojo)
#define LED_BRIGHT        24       // 0..255
