/*
 * Prueba del enlace PC <-> dsPIC sin Simulink (etapa 2 de docs/propuesta.pdf).
 *
 * Envía N tramas con SPI_ReadWrite y contabiliza errores de encabezado, CRC,
 * número de secuencia y los reportados por el dsPIC en el byte status. Mide
 * además la duración de cada transferencia. El criterio de aceptación es la
 * ausencia de errores en al menos 100 000 tramas.
 *
 * Por omisión la salida analógica queda deshabilitada (reposo, VOUTA = 0 V) aunque el campo
 * del DAC varía, de modo que se ejercita el protocolo sin mover el motor. Con
 * -salida se envía una rampa triangular de +/-1 V para verificarla con
 * osciloscopio. Con -voltaje V la salida se mantiene en V volts durante toda
 * la prueba, para medirla con multímetro.
 *
 * Compilación en Windows (x64 Native Tools Command Prompt de Visual Studio):
 *   compilar.bat
 * libmpsse.dll y msvcr120.dll deben estar junto al ejecutable. Se incluye un
 * ejecutable ya compilado.
 *
 * Compilación en Linux (requiere libftdi1, ver ../comun/mpsse_linux.h):
 *   make
 * En Linux, -lazo une MOSI con MISO dentro del FT2232H y verifica que cada
 * byte recibido sea igual al enviado. Sirve para probar el FT2232H y medir la
 * duración de las transferencias sin el dsPIC conectado.
 *
 * Con -registro se escribe un CSV con una línea por trama (tiempos, bytes
 * enviados y recibidos, resultado), del que herramientas/reporte genera el
 * reporte de la prueba.
 *
 * -reloj cambia la frecuencia de SCK (por omisión 1 MHz, la de daqPic).
 *
 * Fase 2 (make prueba_enlace_fase2, -DDAQ_FASE2): la trama es de 16 bytes y
 * la respuesta trae además los cuatro canales del ADS8343. Requiere en el
 * dsPIC el firmware MPLAB/dsPicDaqFase2.hex. Cada medio segundo imprime los
 * cuatro canales en mV y al final su mínimo, media y máximo. -vref y -com
 * son los mV medidos en el nodo del divisor (1650 por omisión).
 *
 * Uso: prueba_enlace [-n tramas] [-periodo us] [-reloj Hz] [-salida | -voltaje V]
 *                    [-lazo] [-registro archivo.csv]
 *      prueba_enlace_fase2 [las mismas] [-vref mV] [-com mV]
 */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

#ifndef _WIN32
#include <csignal>
#endif
#include "../comun/enlace_prueba.h"

#ifdef _WIN32
static volatile LONG detener = 0;

static BOOL WINAPI manejar_ctrl_c(DWORD evento)
{
    if (evento == CTRL_C_EVENT || evento == CTRL_BREAK_EVENT) {
        InterlockedExchange(&detener, 1);
        return TRUE;
    }
    return FALSE;
}
#else
static volatile sig_atomic_t detener = 0;

static void manejar_ctrl_c(int)
{
    detener = 1;
}
#endif

int main(int argc, char **argv)
{
    unsigned long total = 100000ul;
    double periodo_us = 0.0;
    DWORD reloj = 1000000;
    bool salida = false;
    bool fijo = false;
    double voltaje = 0.0;
    bool lazo = false;
    const char *ruta_registro = NULL;
#ifdef DAQ_FASE2
    double vref_mv = DAQ_ADC_VREF_MV;
    double com_mv = DAQ_ADC_COM_MV;
#endif

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-n") && i + 1 < argc) {
            total = strtoul(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "-periodo") && i + 1 < argc) {
            periodo_us = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-reloj") && i + 1 < argc) {
            reloj = (DWORD)strtoul(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "-salida")) {
            salida = true;
        } else if (!strcmp(argv[i], "-voltaje") && i + 1 < argc) {
            salida = true;
            fijo = true;
            voltaje = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-registro") && i + 1 < argc) {
            ruta_registro = argv[++i];
#ifdef DAQ_FASE2
        } else if (!strcmp(argv[i], "-vref") && i + 1 < argc) {
            vref_mv = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-com") && i + 1 < argc) {
            com_mv = atof(argv[++i]);
#endif
#ifndef _WIN32
        } else if (!strcmp(argv[i], "-lazo")) {
            lazo = true;
#endif
        } else {
            fprintf(stderr, "Uso: %s [-n tramas] [-periodo us] [-reloj Hz] [-salida | -voltaje V]%s"
                            " [-registro archivo.csv]%s\n", argv[0],
#ifdef _WIN32
                    "",
#else
                    " [-lazo]",
#endif
#ifdef DAQ_FASE2
                    " [-vref mV] [-com mV]");
#else
                    "");
#endif
            return 2;
        }
    }

#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCtrlHandler(manejar_ctrl_c, TRUE);
#else
    signal(SIGINT, manejar_ctrl_c);
#endif
    FILE *registro = NULL;
    if (ruta_registro != NULL) {
        registro = fopen(ruta_registro, "w");
        if (registro == NULL) {
            fprintf(stderr, "No se pudo crear %s.\n", ruta_registro);
            return 2;
        }
        char comando[512] = "";
        for (int i = 0; i < argc; i++) {
            if (i > 0) strncat(comando, " ", sizeof comando - strlen(comando) - 1);
            strncat(comando, argv[i], sizeof comando - strlen(comando) - 1);
        }
        registro_encabezado(registro, comando);
    }

    FT_HANDLE h = NULL;
    char error[128];
    DaqCanal canal;
    if (!enlace_abrir(reloj, lazo, &h, error, sizeof error, &canal)) {
        fprintf(stderr, "%s\n", error);
        return 2;
    }
    printf("Interfaz %c del FT2232H (canal %lu)\n", canal.interfaz, (unsigned long)canal.canal);
    if (!lazo && !canal.responde) {
        printf("Aviso: el dsPIC no respondió por ninguna interfaz (%s); se prueba la %c.\n",
               canal.detalle, canal.interfaz);
#ifdef DAQ_FASE2
        printf("       Esta es la versión de la fase 2 (trama de %u bytes): el dsPIC debe tener\n"
               "       MPLAB/dsPicDaqFase2.hex. Con dsPicDaq.hex usa prueba_enlace.\n",
               (unsigned)DAQ_TRAMA_LEN);
#endif
    }
#ifdef DAQ_FASE2
    printf("FASE 2: trama de %u bytes, ADS8343 con VREF = %.0f mV y COM = %.0f mV\n",
           (unsigned)DAQ_TRAMA_LEN, vref_mv, com_mv);
#endif

    char texto_salida[48];
    if (fijo) {
        snprintf(texto_salida, sizeof texto_salida, "fija en %+.3f V (código %u)", voltaje,
                 (unsigned)daq_voltaje_a_dac(voltaje));
    } else {
        snprintf(texto_salida, sizeof texto_salida, "%s",
                 salida ? "rampa +/-1 V" : "deshabilitada (reposo)");
    }
    printf("Tramas: %lu, SCK: %lu kHz, periodo: %s, salida: %s%s\n", total,
           (unsigned long)(reloj / 1000u),
           periodo_us > 0.0 ? "fijo" : "lo más rápido posible",
           texto_salida,
           lazo ? ", lazo interno MOSI -> MISO (sin dsPIC)" : "");

    EstadoPrueba e;
    prueba_iniciar(&e);
    const Contadores &c = e.c;

    const double inicio = reloj_us();
    double siguiente = inicio;
#ifdef DAQ_FASE2
    double siguiente_adc = inicio;
#endif

    for (unsigned long k = 0; k < total && !detener; k++) {
        Trama t;
        const uint16_t dac = fijo ? daq_voltaje_a_dac(voltaje) : salida ? rampa(k) : aleatorio();
        const uint8_t flags = salida ? DAQ_FLAG_SALIDA_HAB : 0u;
        DWORD n = 0;

        t.k = k;
        daq_armar_trama_pc(t.tx, (uint8_t)k, dac, flags);

        if (periodo_us > 0.0) {
            siguiente += periodo_us;
            while (reloj_us() < siguiente) {
            }
        }

        const double t0 = reloj_us();
        t.t_us = t0 - inicio;
        FT_STATUS st = SPI_ReadWrite(h, t.rx, t.tx, DAQ_TRAMA_LEN, &n, kOpciones);
        t.dt_us = reloj_us() - t0;
        prueba_procesar(&e, &t, st, n, lazo);
        registrar(registro, &t);

#ifdef DAQ_FASE2
        /* Lectura del ADC cada medio segundo */
        if (!lazo && t.status >= 0 && t.k > 0 && t0 >= siguiente_adc) {
            siguiente_adc = t0 + 500000.0;
            printf("  ADC [mV]  CH0 %6.0f  CH1 %6.0f  CH2 %6.0f  CH3 %6.0f   posición %ld\n",
                   daq_adc_a_mv(t.adc[0], vref_mv, com_mv), daq_adc_a_mv(t.adc[1], vref_mv, com_mv),
                   daq_adc_a_mv(t.adc[2], vref_mv, com_mv), daq_adc_a_mv(t.adc[3], vref_mv, com_mv),
                   (long)t.posicion);
        }
#endif
        if (t.resultado != RES_USB && (k + 1) % 10000u == 0) {
            if (lazo) {
                printf("  %7lu tramas\n", k + 1);
            } else {
                printf("  %7lu tramas, posición %ld\n", k + 1, (long)t.posicion);
            }
        }
    }

    const double fin = reloj_us();
    enlace_cerrar(h, lazo, (uint8_t)c.tramas);
    if (registro != NULL) fclose(registro);

    const double t_total = (fin - inicio) * 1e-6;
    const unsigned long reinicios = prueba_reinicios(&c);
    const unsigned long errores = prueba_errores(&c);

    printf("\nTramas enviadas:            %lu en %.2f s (%.0f tramas/s)\n", c.tramas,
           t_total, t_total > 0.0 ? (double)c.tramas / t_total : 0.0);
    printf("Errores en la PC\n");
    printf("  USB / longitud:           %lu\n", c.err_usb);
    if (lazo) {
        printf("  eco distinto del envío:   %lu\n", c.err_eco);
    }
    printf("  encabezado:               %lu\n", c.err_inicio);
    printf("  CRC:                      %lu\n", c.err_crc);
    printf("  número de secuencia:      %lu\n", c.err_seq);
    printf("Errores reportados por el dsPIC\n");
    printf("  CRC:                      %lu\n", c.pic_crc);
    printf("  encabezado:               %lu\n", c.pic_inicio);
    printf("  longitud:                 %lu\n", c.pic_longitud);
    printf("  vigilancia:               %lu\n", c.pic_vigilancia);
    printf("  reinicios:                %lu\n", reinicios);
    for (int i = 1; i < 16; i++) {
        if (c.pic_reinicio[i] > 0) {
            printf("    %-30s %lu\n", kCausasReinicio[i], c.pic_reinicio[i]);
        }
    }
    if (c.tramas > 0) {
        printf("Duración de SPI_ReadWrite:  mín %.0f us, media %.0f us, máx %.0f us\n",
               e.t_min, e.t_suma / (double)c.tramas, e.t_max);
        for (int i = 0; i < kCubetas; i++) {
            if (e.histograma[i] == 0) continue;
            if (i < kCubetas - 1) {
                printf("  %5.0f - %5.0f us: %lu\n", i * kAnchoCubeta,
                       (i + 1) * kAnchoCubeta, e.histograma[i]);
            } else {
                printf("  >= %5.0f us:       %lu\n", i * kAnchoCubeta, e.histograma[i]);
            }
        }
    }
#ifdef DAQ_FASE2
    if (!lazo) {
        if (e.adc_n == 0) {
            printf("ADS8343: no llegó ninguna respuesta válida\n");
        } else {
            printf("ADS8343 (%lu lecturas, VREF %.0f mV, COM %.0f mV)\n", e.adc_n, vref_mv, com_mv);
            printf("            mín [mV]  media [mV]  máx [mV]   códigos mín / máx\n");
            for (unsigned i = 0; i < DAQ_ADC_CANALES; i++) {
                printf("  CH%u      %8.0f    %8.0f  %8.0f   %6d / %6d\n", i,
                       daq_adc_a_mv(e.adc_min[i], vref_mv, com_mv),
                       daq_adc_a_mv((int16_t)(e.adc_suma[i] / (double)e.adc_n), vref_mv, com_mv),
                       daq_adc_a_mv(e.adc_max[i], vref_mv, com_mv),
                       e.adc_min[i], e.adc_max[i]);
            }
            /* Sin conversiones DOUT queda fijo: en bajo todos los códigos
             * son 0 (COM) y en alto, -1. */
            bool todos_cero = true, todos_menos_uno = true;
            for (unsigned i = 0; i < DAQ_ADC_CANALES; i++) {
                if (e.adc_min[i] != 0 || e.adc_max[i] != 0) todos_cero = false;
                if (e.adc_min[i] != -1 || e.adc_max[i] != -1) todos_menos_uno = false;
            }
            if (todos_cero) {
                printf("  Aviso: todos los códigos son 0 (DOUT siempre en bajo). El ADC no convierte:\n"
                       "  revisa CS (RB7 -> 15), DIN (RB2 -> 14), DCLK (RB0 -> 16), SHDN (7) a 3.3 V\n"
                       "  y que DOUT (12 -> RB1) no esté en corto a GND.\n");
            } else if (todos_menos_uno) {
                printf("  Aviso: todos los códigos son -1 (DOUT siempre en alto): revisa DOUT (12 -> RB1).\n");
            }
        }
    }
#endif
    printf("\nResultado: %s\n", errores == 0 ? "SIN ERRORES" : "CON ERRORES");
    return errores == 0 ? 0 : 1;
}
