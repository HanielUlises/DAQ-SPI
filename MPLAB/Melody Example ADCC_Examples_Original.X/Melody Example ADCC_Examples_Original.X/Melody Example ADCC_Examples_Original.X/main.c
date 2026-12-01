/*
 * Prueba de lectura del ADS8343 (ADC de 16 bits, 4 canales) por SPI2.
 *
 * Conexiones (dsPIC33CK64MC105 -> ADS8343):
 *   RB0  SCK2  -> DCLK  (16)
 *   RB2  SDO2  -> DIN   (14)
 *   RB1  SDI2  <- DOUT  (12)
 *   RB10 GPIO  -> CS    (15), activo en bajo
 *   RB3  GPIO  <- BUSY  (13), no se usa en modo de reloj externo
 *   RC10 U1TX  -> terminal serial (printf)
 *
 * Cada conversión es una trama de 32 relojes con CS en bajo (figura 8 de la
 * hoja de datos SBAS183C):
 *   - byte 0: control. DIN se toma en el flanco de subida de DCLK.
 *   - reloj 9: BUSY en alto mientras se decide el MSB; DOUT aún no es válido.
 *   - relojes 10 a 25: D15..D0, que cambian en el flanco de bajada.
 *   - relojes 26 a 32: ceros.
 * Por eso el resultado llega corrido un bit:
 *   rx[1] = x D15..D9,  rx[2] = D8..D1,  rx[3] = D0 0..0
 *
 * El SPI2 queda en modo 0 (CKP = 0, CKE = 1): el dsPIC saca DIN en el flanco
 * de bajada y muestrea DOUT en el de subida, como pide el ADS8343.
 * SCK = FCY / (2 · (SPI2BRGL + 1)) = 4 MHz / 32 = 125 kHz.
 */

#include "mcc_generated_files/system/system.h"
#include "mcc_generated_files/system/pins.h"
#include "mcc_generated_files/spi_host/spi2.h"
#include <stdint.h>
#include <stdio.h>
#include <xc.h>

#define FCY 4000000UL
#include <libpic30.h>

/* Byte de control: S A2 A1 A0 - SGL/DIF PD1 PD0.
 * S = 1 (inicio), SGL/DIF = 1 (una sola terminal, contra COM) y
 * PD1 = PD0 = 1 (reloj externo, sin apagado entre conversiones).
 * A2..A0 según la tabla III: CH0 = 001, CH1 = 101, CH2 = 010, CH3 = 110. */
#define ADS8343_CTRL(a2a1a0)  ((uint8_t)(0x80U | ((a2a1a0) << 4) | 0x07U))

static const uint8_t ads8343_ctrl[4] = {
    ADS8343_CTRL(1U),   /* CH0: 0x97 */
    ADS8343_CTRL(5U),   /* CH1: 0xD7 */
    ADS8343_CTRL(2U),   /* CH2: 0xA7 */
    ADS8343_CTRL(6U),   /* CH3: 0xE7 */
};

/* Referencia y COM del montaje, en mV. Con VCC = 3.3 V, VREF no puede pasar
 * de VCC/2 = 1.65 V. Con COM = VREF el canal cubre de 0 a 2·VREF contra GND.
 * Ajustar si el montaje usa otros valores. */
#define ADS8343_VREF_MV  1650L
#define ADS8343_COM_MV   1650L

#define ADS8343_CS_ALTO()  (_LATB10 = 1)
#define ADS8343_CS_BAJO()  (_LATB10 = 0)

/* Diagnóstico de la última conversión: bytes crudos, BUSY (RB3) justo
 * después del byte de control y DOUT (RB1) con CS en alto. Con el pull-up
 * de RB1, DOUT en alta impedancia se lee 1; si se lee 0, algo lo jala a GND. */
static uint8_t diag_rx[4];
static uint8_t diag_busy;
static uint8_t diag_dout_cs_alto;

/* Hace una conversión del canal indicado y regresa el código en complemento
 * a dos: 0x8000 = COM - VREF, 0x0000 = COM, 0x7FFF = COM + VREF. */
static int16_t ads8343_leer(uint8_t canal)
{
    uint8_t rx[4];

    diag_dout_cs_alto = _RB1;
    ADS8343_CS_BAJO();              /* tCSS >= 100 ns: sobra a 125 kHz */
    rx[0] = SPI2_ByteExchange(ads8343_ctrl[canal]);
    /* Tras el 8.º flanco de bajada BUSY queda en alto hasta el siguiente. */
    diag_busy = _RB3;
    rx[1] = SPI2_ByteExchange(0x00);
    rx[2] = SPI2_ByteExchange(0x00);
    rx[3] = SPI2_ByteExchange(0x00);
    ADS8343_CS_ALTO();
    for (uint8_t i = 0; i < 4U; i++) diag_rx[i] = rx[i];

    uint16_t codigo = ((uint16_t)(rx[1] & 0x7FU) << 9)
                    | ((uint16_t)rx[2] << 1)
                    | (uint16_t)(rx[3] >> 7);
    return (int16_t)codigo;
}

/* Estado de una entrada leída una vez con pull-up y otra con pull-down:
 * 0 = el ADS8343 la mantiene en bajo, 1 = en alto, Z = nadie la maneja. */
static char linea_estado(uint8_t con_pu, uint8_t con_pd)
{
    if (con_pu && !con_pd) return 'Z';
    if (!con_pu && !con_pd) return '0';
    if (con_pu && con_pd) return '1';
    return '?';
}

/* DOUT (RB1) y BUSY (RB3) con CS en alto y en bajo, sin reloj. Con CS en
 * alto ambas quedan en alta impedancia (Z); con CS en bajo el ADS8343 las
 * maneja y, sin reloj, las deja en 0. Si con CS en bajo siguen en Z, el chip
 * no recibe CS, no está alimentado o DOUT y BUSY no llegan al dsPIC. */
static void diag_pines(char *dout_cs1, char *busy_cs1,
                       char *dout_cs0, char *busy_cs0)
{
    uint8_t pu_dout, pu_busy, pd_dout, pd_busy;

    for (uint8_t cs = 1; ; cs = 0)
    {
        _LATB10 = cs;
        _CNPDB1 = 0; _CNPDB3 = 0; _CNPUB1 = 1; _CNPUB3 = 1;
        __delay_us(200);
        pu_dout = _RB1; pu_busy = _RB3;
        _CNPUB1 = 0; _CNPUB3 = 0; _CNPDB1 = 1; _CNPDB3 = 1;
        __delay_us(200);
        pd_dout = _RB1; pd_busy = _RB3;
        if (cs) {
            *dout_cs1 = linea_estado(pu_dout, pd_dout);
            *busy_cs1 = linea_estado(pu_busy, pd_busy);
        } else {
            *dout_cs0 = linea_estado(pu_dout, pd_dout);
            *busy_cs0 = linea_estado(pu_busy, pd_busy);
            break;
        }
    }
    ADS8343_CS_ALTO();
    /* Deja las resistencias como las usa ads8343_leer(). */
    _CNPDB1 = 0; _CNPUB3 = 0; _CNPUB1 = 1; _CNPDB3 = 1;
}

/* Voltaje del canal contra GND, en mV. */
static int32_t ads8343_a_mv(int16_t codigo)
{
    return ADS8343_COM_MV + ((int32_t)codigo * ADS8343_VREF_MV) / 32768L;
}

int main(void)
{
    SYSTEM_Initialize();

    ADS8343_CS_ALTO();
    _LATB4 = 1;         /* SYNC del DAC8554 en alto: que ignore estas tramas */
    _CNPUB1 = 1;       /* pull-up en DOUT (RB1) para el diagnóstico */
    _CNPDB3 = 1;        /* pull-down en BUSY (RB3): en alta impedancia lee 0 */
    SPI2_Initialize();
    SPI2_Open(0);       /* índice de config[]: SPI2BRGL = 15, SPI2CON1L = 0x121 */

    /* Al arranque no se sabe en qué modo de reloj quedó el ADS8343, y un
     * cambio de modo cuesta una conversión extra: la primera se descarta. */
    (void)ads8343_leer(0);

    while (1)
    {
        for (uint8_t canal = 0; canal < 4U; canal++)
        {
            int16_t codigo = ads8343_leer(canal);
            printf("CH%u: %6d (0x%04X) %5ld mV   ", canal, codigo,
                   (uint16_t)codigo, (long)ads8343_a_mv(codigo));
        }
        printf("\r\n  diag CH3: rx = %02X %02X %02X %02X  BUSY = %u  DOUT(CS alto) = %u\r\n",
               diag_rx[0], diag_rx[1], diag_rx[2], diag_rx[3],
               diag_busy, diag_dout_cs_alto);
        char d1, b1, d0, b0;
        diag_pines(&d1, &b1, &d0, &b0);
        printf("  pines: CS alto -> DOUT %c BUSY %c (debe ser Z Z) | "
               "CS bajo -> DOUT %c BUSY %c (debe ser 0 0)\r\n", d1, b1, d0, b0);
        IO_LED_Toggle();
        __delay_ms(250);
    }
}
