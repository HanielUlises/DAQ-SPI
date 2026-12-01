/*
 * DAQ-SPI: firmware con trama full-duplex de longitud fija.
 *
 * El enlace con la PC (SPI1 + DMA) se atiende por completo en interrupciones;
 * el lazo principal solo transmite al DAC los valores nuevos.
 *
 * Versión de la fase 2 (compilar.sh fase2 -> dsPicDaqFase2.hex): además, el
 * lazo principal convierte un canal del ADS8343 por vuelta (CH0, CH1, CH2,
 * CH3, CH0, ...) y el enlace envía los cuatro últimos códigos en cada
 * respuesta. Entre dos conversiones se atiende el DAC, así que una escritura
 * pendiente espera a lo más una conversión (unos 50 us).
 */
#include "mcc_generated_files/system/system.h"
#include "mcc_generated_files/qei/qei1.h"
#include "../../protocolo/daq_protocolo.h"
#include "dac.h"
#include "enlace.h"
#ifdef DAQ_FASE2
#include "adc.h"
#endif
#include "reinicio.h"
#include "reloj.h"

int main(void)
{
    uint16_t valor;
    uint16_t ultimo;
#ifdef DAQ_FASE2
    uint8_t canal = 0u;
#endif

    reinicio_registrar();
    SYSTEM_Initialize();
    reloj_inicializar();

    /* Filtro digital del QEI: MCC lo deja con el reloj de periféricos sin
     * dividir; con FP = 50 MHz se divide entre 16 para rechazar pulsos de
     * menos de ~1 us, como con el reloj anterior de 4 MHz. */
    QEI1IOCbits.QFDIV = 4;
    QEI1_Enable();

    dac_inicializar();
    dac_escribir(DAQ_DAC_REPOSO);
    ultimo = DAQ_DAC_REPOSO;

#ifdef DAQ_FASE2
    adc_inicializar();
#endif

    enlace_inicializar();

    while (1)
    {
        if (enlace_dac_pendiente(&valor) && (valor != ultimo))
        {
            dac_escribir(valor);
            ultimo = valor;
        }
#ifdef DAQ_FASE2
        enlace_adc_actualizar(canal, adc_leer(canal));
        canal = (uint8_t)((canal + 1u) & 3u);
#endif
    }
}
