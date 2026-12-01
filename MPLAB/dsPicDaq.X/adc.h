/*
 * ADS8343 (Texas Instruments) en SPI2, compartido con el DAC8554. Sólo forma
 * parte de la versión de la fase 2 (compilar.sh fase2, DAQ_FASE2).
 */
#ifndef ADC_H
#define ADC_H

#include <stdint.h>

/* Configura CS (RB7) y SDI2 (RB1) y descarta la primera conversión. Debe
 * llamarse después de dac_inicializar(). */
void adc_inicializar(void);

/* Convierte el canal 0..3 y regresa el código en complemento a dos:
 * -32768 = COM - VREF, 0 = COM, 32767 = COM + VREF. Deja SPI2 como lo usa
 * el DAC. */
int16_t adc_leer(uint8_t canal);

#endif /* ADC_H */
