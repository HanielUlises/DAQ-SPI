/*
 * ADS8343 en SPI2 (versión de la fase 2).
 *
 * Conexiones (dsPIC33CK64MC105 -> ADS8343 en el PA0017C):
 *   RB0  SCK2  -> DCLK (16)   compartido con SCLK del DAC8554
 *   RB2  SDO2  -> DIN  (14)   compartido con DIN del DAC8554
 *   RB1  SDI2  <- DOUT (12)
 *   RB7  GPIO  -> CS   (15)   activo en bajo
 * En la prueba aislada (proyecto Melody Example) CS iba en RB10, que aquí es
 * SS1 del enlace con la PC; por eso pasa a RB7. BUSY (13) no se usa.
 *
 * La conversión es la de la prueba aislada: trama de 32 relojes con CS en
 * bajo, byte de control con reloj externo (PD1 = PD0 = 1) y resultado
 * corrido un bit (rx[1] = x D15..D9, rx[2] = D8..D1, rx[3] = D0 0..0).
 *
 * El ADS8343 toma DIN en el flanco de subida (CKE = 1) y el DAC8554 en el de
 * bajada (CKE = 0), así que cada conversión cambia SPI2 al modo del ADC y lo
 * regresa al del DAC al terminar. CKE y el divisor sólo pueden cambiarse con
 * el módulo apagado.
 */
#include <xc.h>
#include <libpic30.h>

#include "adc.h"
#include "mcc_generated_files/spi_host/spi2.h"

/* Byte de control: S A2 A1 A0 - SGL/DIF PD1 PD0, con S = 1, una sola
 * terminal y reloj externo. A2..A0 según la tabla III de SBAS183C. */
#define ADS8343_CTRL(a2a1a0)    ((uint8_t)(0x80u | ((a2a1a0) << 4) | 0x07u))

static const uint8_t ads8343_ctrl[4] = {
    ADS8343_CTRL(1u),   /* CH0: 0x97 */
    ADS8343_CTRL(5u),   /* CH1: 0xD7 */
    ADS8343_CTRL(2u),   /* CH2: 0xA7 */
    ADS8343_CTRL(6u),   /* CH3: 0xE7 */
};

/* SCK = FP / (2 (SPI2BRGL + 1)) con FP = 50 MHz:
 * ADC 31 -> 781 kHz (una conversión de 32 relojes tarda 41 us);
 * DAC 15 -> 1.56 MHz, el valor de MCC que usa dac.c. */
#define ADC_SPI2BRG             31u
#define DAC_SPI2BRG             15u

/* PPS: RB1 corresponde a RP33 */
#define PPS_RP_RB1              33u

/* tCSS >= 100 ns entre CS en bajo y el primer flanco: 5 ciclos de 20 ns */
#define ADC_TCY_CSS             5u

#define ADS8343_CS_ALTO()       (_LATB7 = 1)
#define ADS8343_CS_BAJO()       (_LATB7 = 0)

static void spi2_modo(uint16_t cke, uint16_t brg)
{
    SPI2CON1Lbits.SPIEN = 0U;
    SPI2CON1Lbits.CKE = cke;
    SPI2BRGL = brg;
    SPI2CON1Lbits.SPIEN = 1U;
}

void adc_inicializar(void)
{
    /* MCC deja RB7 y RB1 como entradas analógicas. */
    ADS8343_CS_ALTO();
    _ANSELB7 = 0;
    _TRISB7 = 0;
    _ANSELB1 = 0;
    _TRISB1 = 1;

    __builtin_write_RPCON(0x0000);
    RPINR22bits.SDI2R = PPS_RP_RB1;
    __builtin_write_RPCON(0x0800);

    /* No se sabe en qué modo de reloj quedó el ADS8343 y un cambio de modo
     * cuesta una conversión: la primera se descarta. */
    (void)adc_leer(0u);
}

int16_t adc_leer(uint8_t canal)
{
    uint8_t rx1;
    uint8_t rx2;
    uint8_t rx3;
    uint16_t codigo;

    spi2_modo(1U, ADC_SPI2BRG);
    ADS8343_CS_BAJO();
    __delay32(ADC_TCY_CSS);
    (void)SPI2_ByteExchange(ads8343_ctrl[canal & 3u]);
    rx1 = SPI2_ByteExchange(0x00u);
    rx2 = SPI2_ByteExchange(0x00u);
    rx3 = SPI2_ByteExchange(0x00u);
    ADS8343_CS_ALTO();
    spi2_modo(0U, DAC_SPI2BRG);

    codigo = ((uint16_t)(rx1 & 0x7Fu) << 9)
           | ((uint16_t)rx2 << 1)
           | (uint16_t)(rx3 >> 7);
    return (int16_t)codigo;
}
