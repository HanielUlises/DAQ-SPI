/*
 * Protocolo de comunicación PC <-> dsPIC (DAQ-SPI).
 *
 * Una sola transferencia SPI full-duplex de DAQ_TRAMA_LEN bytes por paso de
 * simulación, delimitada por CS. La respuesta que el dsPIC envía en la
 * transferencia k se construye al terminar la transferencia k-1.
 *
 * Este archivo lo comparten el firmware (XC-DSC) y el software de la PC
 * (MSVC/MinGW), por lo que se limita a C99 sin dependencias.
 *
 * Referencia: docs/propuesta.pdf, sección "Formato de trama".
 */
#ifndef DAQ_PROTOCOLO_H
#define DAQ_PROTOCOLO_H

#include <stdint.h>

/* Fase 2 (DAQ_FASE2 definido al compilar): la trama crece a 16 bytes y la
 * respuesta del dsPIC agrega los cuatro canales del ADS8343. Sin DAQ_FASE2
 * todo queda como en la fase 1 (8 bytes), que es lo que usan Simulink, el
 * visor y el firmware dsPicDaq.hex. Ambos lados del enlace deben compilarse
 * igual: dsPicDaqFase2.hex sólo habla con prueba_enlace_fase2. */
#ifdef DAQ_FASE2
#define DAQ_TRAMA_LEN           16u
#else
#define DAQ_TRAMA_LEN           8u
#endif

/* Encabezados */
#define DAQ_INICIO_PC           0xA5u   /* PC -> dsPIC (MOSI) */
#define DAQ_INICIO_PIC          0x5Au   /* dsPIC -> PC (MISO) */

/* Trama PC -> dsPIC. Los bytes entre FLAGS y CRC van en 0. */
#define DAQ_PC_INICIO           0u
#define DAQ_PC_SEQ              1u
#define DAQ_PC_DAC_H            2u
#define DAQ_PC_DAC_L            3u
#define DAQ_PC_FLAGS            4u
#define DAQ_PC_CRC              (DAQ_TRAMA_LEN - 1u)

/* Trama dsPIC -> PC */
#define DAQ_PIC_INICIO          0u
#define DAQ_PIC_SEQ             1u      /* eco de la última trama válida */
#define DAQ_PIC_ENC0            2u      /* int32 con signo, little-endian */
#define DAQ_PIC_STATUS          6u
#ifdef DAQ_FASE2
#define DAQ_PIC_ADC0            7u      /* 4 canales, int16 little-endian c/u */
#define DAQ_ADC_CANALES         4u
#endif
#define DAQ_PIC_CRC             (DAQ_TRAMA_LEN - 1u)

/* Byte flags (PC -> dsPIC) */
#define DAQ_FLAG_SALIDA_HAB     0x01u   /* 0: el DAC va a DAQ_DAC_REPOSO */
#define DAQ_FLAG_RESET_ENC      0x02u   /* pone en cero el contador del QEI */

/* Byte status (dsPIC -> PC). Se reportan una vez y se limpian. */
#define DAQ_STATUS_ERR_CRC      0x01u
#define DAQ_STATUS_ERR_INICIO   0x02u
#define DAQ_STATUS_VIGILANCIA   0x04u   /* expiró el temporizador de vigilancia */
#define DAQ_STATUS_ERR_LONGITUD 0x08u   /* la trama no tuvo DAQ_TRAMA_LEN bytes */

/* Los 4 bits altos del status indican que el dsPIC arrancó y por qué. Se
 * envían una sola vez, en la primera respuesta que construye la interrupción
 * de fin de trama después del arranque (no en la respuesta inicial, que se
 * arma antes de recibir tramas). 0 significa que no hubo reinicio. */
#define DAQ_STATUS_REINICIO     0xF0u
#define DAQ_STATUS_REINICIO_POS 4u
#define DAQ_REINICIO_ENCENDIDO      1u  /* POR */
#define DAQ_REINICIO_BAJO_VOLTAJE   2u  /* BOR sin POR */
#define DAQ_REINICIO_MCLR           3u  /* terminal MCLR */
#define DAQ_REINICIO_WATCHDOG       4u
#define DAQ_REINICIO_SOFTWARE       5u  /* instrucción reset sin trampa registrada */
#define DAQ_REINICIO_OPCODE         6u  /* opcode ilegal o W sin inicializar */
#define DAQ_REINICIO_CONFIGURACION  7u  /* discrepancia en registros de configuración */
#define DAQ_REINICIO_TRAMPA_OSC     8u  /* trampas: el manejador ejecuta reset */
#define DAQ_REINICIO_TRAMPA_PILA    9u
#define DAQ_REINICIO_TRAMPA_DIR     10u /* error de dirección */
#define DAQ_REINICIO_TRAMPA_MAT     11u
#define DAQ_REINICIO_TRAMPA_DMA     12u /* error de dirección del DMA (DAE) */
#define DAQ_REINICIO_TRAMPA_HARD    13u
#define DAQ_REINICIO_TRAMPA_OTRA    14u
#define DAQ_REINICIO_DESCONOCIDO    15u

/* Conversión de voltaje. El intervalo [-2.5, 2.5] V ocupa toda la escala del
 * DAC: valor = (65535 / 5) (V + 2.5), o sea 0 para -2.5 V, 32767 para 0 V y
 * 65535 para 2.5 V. Con VREFH (terminal 3) en VTG, 3.3 V medidos,
 * VOUTA = 3.3 valor / 65536 = 0.66 (V + 2.5), de 0 a 3.3 V, con 1.65 V para
 * 0 V.
 *
 * Reposo (arranque del dsPIC, inicio y fin de la simulación, salida
 * deshabilitada y vigilancia): DAQ_DAC_REPOSO, el código de 0 V de la escala
 * (medio rango, 32767), con el que VOUTA marca 1.65 V. Se comprobó en el
 * montaje que ése es el nivel de reposo de la etapa que sigue al DAC. */
#define DAQ_VREF                2.5     /* VREFH - VREFL del DAC8554, V */
#define DAQ_V_MAX               2.5
#define DAQ_VOUT_MAX            2.5     /* VOUTA con DAQ_V_MAX, V */
#define DAQ_DAC_ESCALA          (65535.0 * DAQ_VOUT_MAX / (2.0 * DAQ_V_MAX * DAQ_VREF))
#define DAQ_DAC_CERO            ((uint16_t)(DAQ_DAC_ESCALA * DAQ_V_MAX))  /* 0 V */
#define DAQ_DAC_REPOSO          DAQ_DAC_CERO    /* 0 V: VOUTA = 1.65 V */

/* CRC-8, polinomio 0x07, valor inicial 0x00, sin reflexión (CRC-8/SMBUS).
 * Valor de verificación: daq_crc8("123456789", 9) = 0xF4.
 * Se usa tabla para acortar la interrupción de fin de trama en el dsPIC. */
static const uint8_t daq_crc8_tabla[256] = {
    0x00u, 0x07u, 0x0Eu, 0x09u, 0x1Cu, 0x1Bu, 0x12u, 0x15u,
    0x38u, 0x3Fu, 0x36u, 0x31u, 0x24u, 0x23u, 0x2Au, 0x2Du,
    0x70u, 0x77u, 0x7Eu, 0x79u, 0x6Cu, 0x6Bu, 0x62u, 0x65u,
    0x48u, 0x4Fu, 0x46u, 0x41u, 0x54u, 0x53u, 0x5Au, 0x5Du,
    0xE0u, 0xE7u, 0xEEu, 0xE9u, 0xFCu, 0xFBu, 0xF2u, 0xF5u,
    0xD8u, 0xDFu, 0xD6u, 0xD1u, 0xC4u, 0xC3u, 0xCAu, 0xCDu,
    0x90u, 0x97u, 0x9Eu, 0x99u, 0x8Cu, 0x8Bu, 0x82u, 0x85u,
    0xA8u, 0xAFu, 0xA6u, 0xA1u, 0xB4u, 0xB3u, 0xBAu, 0xBDu,
    0xC7u, 0xC0u, 0xC9u, 0xCEu, 0xDBu, 0xDCu, 0xD5u, 0xD2u,
    0xFFu, 0xF8u, 0xF1u, 0xF6u, 0xE3u, 0xE4u, 0xEDu, 0xEAu,
    0xB7u, 0xB0u, 0xB9u, 0xBEu, 0xABu, 0xACu, 0xA5u, 0xA2u,
    0x8Fu, 0x88u, 0x81u, 0x86u, 0x93u, 0x94u, 0x9Du, 0x9Au,
    0x27u, 0x20u, 0x29u, 0x2Eu, 0x3Bu, 0x3Cu, 0x35u, 0x32u,
    0x1Fu, 0x18u, 0x11u, 0x16u, 0x03u, 0x04u, 0x0Du, 0x0Au,
    0x57u, 0x50u, 0x59u, 0x5Eu, 0x4Bu, 0x4Cu, 0x45u, 0x42u,
    0x6Fu, 0x68u, 0x61u, 0x66u, 0x73u, 0x74u, 0x7Du, 0x7Au,
    0x89u, 0x8Eu, 0x87u, 0x80u, 0x95u, 0x92u, 0x9Bu, 0x9Cu,
    0xB1u, 0xB6u, 0xBFu, 0xB8u, 0xADu, 0xAAu, 0xA3u, 0xA4u,
    0xF9u, 0xFEu, 0xF7u, 0xF0u, 0xE5u, 0xE2u, 0xEBu, 0xECu,
    0xC1u, 0xC6u, 0xCFu, 0xC8u, 0xDDu, 0xDAu, 0xD3u, 0xD4u,
    0x69u, 0x6Eu, 0x67u, 0x60u, 0x75u, 0x72u, 0x7Bu, 0x7Cu,
    0x51u, 0x56u, 0x5Fu, 0x58u, 0x4Du, 0x4Au, 0x43u, 0x44u,
    0x19u, 0x1Eu, 0x17u, 0x10u, 0x05u, 0x02u, 0x0Bu, 0x0Cu,
    0x21u, 0x26u, 0x2Fu, 0x28u, 0x3Du, 0x3Au, 0x33u, 0x34u,
    0x4Eu, 0x49u, 0x40u, 0x47u, 0x52u, 0x55u, 0x5Cu, 0x5Bu,
    0x76u, 0x71u, 0x78u, 0x7Fu, 0x6Au, 0x6Du, 0x64u, 0x63u,
    0x3Eu, 0x39u, 0x30u, 0x37u, 0x22u, 0x25u, 0x2Cu, 0x2Bu,
    0x06u, 0x01u, 0x08u, 0x0Fu, 0x1Au, 0x1Du, 0x14u, 0x13u,
    0xAEu, 0xA9u, 0xA0u, 0xA7u, 0xB2u, 0xB5u, 0xBCu, 0xBBu,
    0x96u, 0x91u, 0x98u, 0x9Fu, 0x8Au, 0x8Du, 0x84u, 0x83u,
    0xDEu, 0xD9u, 0xD0u, 0xD7u, 0xC2u, 0xC5u, 0xCCu, 0xCBu,
    0xE6u, 0xE1u, 0xE8u, 0xEFu, 0xFAu, 0xFDu, 0xF4u, 0xF3u,
};

static inline uint8_t daq_crc8(const uint8_t *datos, uint8_t n)
{
    uint8_t crc = 0u;
    uint8_t i;

    for (i = 0u; i < n; i++) {
        crc = daq_crc8_tabla[crc ^ datos[i]];
    }
    return crc;
}

/* Convierte un voltaje al código del DAC. Satura a [-DAQ_V_MAX, DAQ_V_MAX]
 * y lleva NaN al reposo. Sólo se usa en la PC. */
static inline uint16_t daq_voltaje_a_dac(double v)
{
    if (!(v == v)) {
        v = 0.0;
    }
    if (v > DAQ_V_MAX) {
        v = DAQ_V_MAX;
    }
    if (v < -DAQ_V_MAX) {
        v = -DAQ_V_MAX;
    }
    return (uint16_t)(DAQ_DAC_ESCALA * (v + DAQ_V_MAX));
}

/* Arma la trama que envía la PC. */
static inline void daq_armar_trama_pc(uint8_t trama[DAQ_TRAMA_LEN], uint8_t seq,
                                      uint16_t dac, uint8_t flags)
{
    uint8_t i;

    trama[DAQ_PC_INICIO] = DAQ_INICIO_PC;
    trama[DAQ_PC_SEQ]    = seq;
    trama[DAQ_PC_DAC_H]  = (uint8_t)(dac >> 8);
    trama[DAQ_PC_DAC_L]  = (uint8_t)dac;
    trama[DAQ_PC_FLAGS]  = flags;
    for (i = DAQ_PC_FLAGS + 1u; i < DAQ_PC_CRC; i++) {
        trama[i] = 0u;
    }
    trama[DAQ_PC_CRC]    = daq_crc8(trama, DAQ_TRAMA_LEN - 1u);
}

/* Verifica encabezado y CRC de la respuesta del dsPIC y extrae sus campos.
 * Devuelve 0 si la trama es válida. */
static inline int daq_leer_trama_pic(const uint8_t trama[DAQ_TRAMA_LEN], uint8_t *seq,
                                     int32_t *posicion, uint8_t *status)
{
    if (trama[DAQ_PIC_INICIO] != DAQ_INICIO_PIC) {
        return -1;
    }
    if (daq_crc8(trama, DAQ_TRAMA_LEN - 1u) != trama[DAQ_PIC_CRC]) {
        return -2;
    }
    *seq = trama[DAQ_PIC_SEQ];
    *posicion = (int32_t)((uint32_t)trama[DAQ_PIC_ENC0]
                        | ((uint32_t)trama[DAQ_PIC_ENC0 + 1u] << 8)
                        | ((uint32_t)trama[DAQ_PIC_ENC0 + 2u] << 16)
                        | ((uint32_t)trama[DAQ_PIC_ENC0 + 3u] << 24));
    *status = trama[DAQ_PIC_STATUS];
    return 0;
}

#ifdef DAQ_FASE2
/* ADS8343 en modo de una sola terminal: cada canal se mide contra COM, en
 * COM +/- VREF. El código es un entero de 16 bits en complemento a dos:
 * -32768 = COM - VREF, 0 = COM y 32767 = COM + VREF. Con COM = VREF =
 * 1.65 V el canal va de 0 a 3.3 V contra GND. Los valores reales se miden
 * en el nodo del divisor y se pasan a prueba_enlace_fase2 con -vref y -com. */
#define DAQ_ADC_VREF_MV         1650.0
#define DAQ_ADC_COM_MV          1650.0

/* Códigos de los cuatro canales de una respuesta ya validada con
 * daq_leer_trama_pic. */
static inline void daq_leer_adc(const uint8_t trama[DAQ_TRAMA_LEN],
                                int16_t adc[DAQ_ADC_CANALES])
{
    uint8_t c;

    for (c = 0u; c < DAQ_ADC_CANALES; c++) {
        adc[c] = (int16_t)((uint16_t)trama[DAQ_PIC_ADC0 + 2u * c]
                         | ((uint16_t)trama[DAQ_PIC_ADC0 + 2u * c + 1u] << 8));
    }
}

/* Voltaje del canal contra GND, en mV. Sólo se usa en la PC. */
static inline double daq_adc_a_mv(int16_t codigo, double vref_mv, double com_mv)
{
    return com_mv + (double)codigo * vref_mv / 32768.0;
}
#endif

#endif /* DAQ_PROTOCOLO_H */
