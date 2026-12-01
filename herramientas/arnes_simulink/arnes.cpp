/* Ejecuta las S-Functions de SIMULINK/DaqPic como lo haría Simulink, contra la
 * tarjeta real: mdlInitializeSizes, mdlInitializeSampleTimes, mdlStart, una
 * pausa de inicialización, luego por paso todos los mdlOutputs y después
 * todos los mdlUpdate, y al final mdlTerminate.
 *
 * Con -DDAQ_FASE2 (make fase2) prueba los bloques de compilar('fase2'): la
 * trama de 16 bytes y daqPicAdc. -sin-tarjeta ejecuta sólo las pruebas que no
 * usan el FT2232H. */
#include <cmath>
#include <cstdio>
#include <ctime>
#include <unistd.h>
#include "simulacion/arnes.h"
#include "../../SIMULINK/DaqPic/daq_bloques.h"

extern SFuncion sfun_daqPicInicio, sfun_daqPicEscribir, sfun_daqPicLeer;
extern SFuncion sfun_initializePic, sfun_escribirPic, sfun_leerPic;
#ifdef DAQ_FASE2
extern SFuncion sfun_daqPicAdc;
#else
extern SFuncion sfun_daqPic;
#endif

static int fallas = 0;
static void revisar(bool ok, const char *que)
{
    printf("  [%s] %s\n", ok ? "ok" : "FALLA", que);
    if (!ok) fallas++;
}

static void preparar(SFuncion &f, SimStruct &S, double ts, double tr)
{
    memset(&S, 0, sizeof S);
    S.params[0].v = ts;
    S.params[1].v = tr;
    f.tamanos(&S);
    f.tiempos(&S);
}

static double voltaje(int k) { return 0.5 * sin(2.0 * M_PI * 0.5 * k * 0.001); }

#ifdef DAQ_FASE2
static bool cerca(double a, double b, double tol) { return fabs(a - b) <= tol; }

/* daqPicAdc contra un estado armado a mano: no usa la tarjeta */
static void prueba_adc_sin_tarjeta()
{
    printf("daqPicAdc sin tarjeta\n");
    SimStruct S;
    preparar(sfun_daqPicAdc, S, 1650.0, 1650.0);
    revisar(S.nin == 1 && S.nout == 1 && S.ancho_out[0] == DAQ_ADC_CANALES,
            "una entrada (llave) y una salida de 4 canales");
    revisar(S.ts == INHERITED_SAMPLE_TIME, "periodo heredado");

    S.in[0][0] = 0.0;
    sfun_daqPicAdc.salidas(&S, 0);
    revisar(S.error != NULL, "rechaza una llave en 0");
    S.error = NULL;

    EstadoDaq e = {};
    e.magia = 0x44415150u;  /* la marca de la fase 1 */
    S.in[0][0] = daq_llave(&e);
    sfun_daqPicAdc.salidas(&S, 0);
    revisar(S.error != NULL, "rechaza la llave de un daqPicInicio de la fase 1");
    S.error = NULL;

    e.magia = DAQ_BLOQUES_MAGIA;
    const int16_t codigos[DAQ_ADC_CANALES] = {-32768, 0, 32767, -16384};
    memcpy(e.adc, codigos, sizeof codigos);
    sfun_daqPicAdc.salidas(&S, 0);
    revisar(S.error == NULL, "acepta la llave de la fase 2");
    revisar(cerca(S.out[0][0], 0.0, 1e-9) && cerca(S.out[0][1], 1.65, 1e-9) &&
            cerca(S.out[0][2], 3.29995, 1e-4) && cerca(S.out[0][3], 0.825, 1e-9),
            "códigos -32768, 0, 32767 y -16384 -> 0, 1.65, 3.3 y 0.825 V");

    SimStruct S2;
    preparar(sfun_daqPicAdc, S2, 1600.0, 1700.0);
    S2.in[0][0] = daq_llave(&e);
    sfun_daqPicAdc.salidas(&S2, 0);
    revisar(cerca(S2.out[0][0], 0.1, 1e-9) && cerca(S2.out[0][1], 1.7, 1e-9),
            "usa VREF y COM de los parámetros (1600 y 1700 mV)");
    sfun_daqPicAdc.terminar(&S);
    sfun_daqPicAdc.terminar(&S2);
}
#endif

#ifndef DAQ_FASE2
static void prueba_daqpic(int pasos)
{
    printf("daqPic, %d pasos a 1 kHz, 300 ms entre mdlStart y el primer paso\n", pasos);
    SimStruct S;
    preparar(sfun_daqPic, S, 0.001, 1.0);
    revisar(S.ts == 0.001 && S.nin == 1 && S.nout == 3, "puertos y periodo");
    sfun_daqPic.inicio(&S);
    revisar(S.error == NULL, S.error ? S.error : "mdlStart sin error");
    if (S.error) { sfun_daqPic.terminar(&S); return; }
    usleep(300000);
    double atrasos_paso1 = -1;
    for (int k = 0; k < pasos; k++) {
        S.in[0][0] = voltaje(k);
        sfun_daqPic.salidas(&S, 0);
        if (k == 0) revisar(S.out[0][0] == 0.0, "posición 0 en el primer paso");
        sfun_daqPic.actualizar(&S, 0);
        if (k == 0) atrasos_paso1 = S.pwork[0] ? 0 : -1;
        if (k == 1) { sfun_daqPic.salidas(&S, 0); atrasos_paso1 = S.out[2][0]; }
    }
    sfun_daqPic.salidas(&S, 0);
    printf("  posición %.0f, errores %.0f, atrasos %.0f\n", S.out[0][0], S.out[1][0], S.out[2][0]);
    revisar(atrasos_paso1 == 0.0, "la pausa de inicialización no cuenta como atraso");
    revisar(S.out[1][0] == 0.0, "sin errores (la vigilancia de la pausa no cuenta)");
    sfun_daqPic.terminar(&S);
    revisar(S.pwork[0] == NULL, "mdlTerminate libera el estado");
}
#endif

static void prueba_bloques(int pasos, bool con_escritura)
{
    printf("daqPicInicio + %sdaqPicLeer, %d pasos a 1 kHz\n",
           con_escritura ? "daqPicEscribir + " : "", pasos);
    SimStruct Si, Se, Sl;
    preparar(sfun_daqPicInicio, Si, 0.001, 1.0);
    preparar(sfun_daqPicEscribir, Se, 0, 0);
    preparar(sfun_daqPicLeer, Sl, 0, 0);
    revisar(Si.nin == 0 && Si.nout == 1 && Se.nin == 2 && Se.nout == 0 &&
            Sl.nin == 1 && Sl.nout == 3, "puertos");
#ifdef DAQ_FASE2
    SimStruct Sa;
    preparar(sfun_daqPicAdc, Sa, DAQ_ADC_VREF_MV, DAQ_ADC_COM_MV);
    double adc_min = 1e9, adc_max = -1e9;
#endif
    revisar(Si.ts == 0.001 && Se.ts == INHERITED_SAMPLE_TIME && Sl.ts == INHERITED_SAMPLE_TIME,
            "periodos (Inicio fijo, los otros heredados)");

    /* Llaves inválidas: cero y una dirección válida sin la marca */
    double otra = 123.0;
    Se.in[0][0] = 0.0;
    sfun_daqPicEscribir.salidas(&Se, 0);
    revisar(Se.error != NULL, "Escribir rechaza una llave en 0");
    Sl.in[0][0] = (double)(uintptr_t)&otra;
    sfun_daqPicLeer.salidas(&Sl, 0);
    revisar(Sl.error != NULL, "Leer rechaza una llave que no viene de Inicio");
    Se.error = Sl.error = NULL;
    /* Una constante entera conectada por error no debe leerse como dirección */
    const double constantes[] = {1.0, 3.0, 1000.0, 0.5, -8.0, 1e300};
    bool rechazadas = true;
    for (double c : constantes) {
        Se.in[0][0] = c;
        sfun_daqPicEscribir.salidas(&Se, 0);
        rechazadas = rechazadas && Se.error != NULL;
        Se.error = NULL;
    }
    revisar(rechazadas, "Escribir rechaza constantes (1, 3, 1000, 0.5, -8, 1e300) sin leerlas");

    sfun_daqPicInicio.inicio(&Si);
    revisar(Si.error == NULL, Si.error ? Si.error : "mdlStart sin error");
    if (Si.error) { sfun_daqPicInicio.terminar(&Si); return; }
    usleep(300000);

    bool dac_ok = true;
    double atrasos_paso1 = -1;
    for (int k = 0; k < pasos; k++) {
        sfun_daqPicInicio.salidas(&Si, 0);
        Se.in[0][0] = Sl.in[0][0] = Si.out[0][0];
        Se.in[1][0] = voltaje(k);
        /* El orden entre Escribir y Leer no debe importar: se alterna */
        if (k % 2) {
            sfun_daqPicLeer.salidas(&Sl, 0);
            if (con_escritura) sfun_daqPicEscribir.salidas(&Se, 0);
        } else {
            if (con_escritura) sfun_daqPicEscribir.salidas(&Se, 0);
            sfun_daqPicLeer.salidas(&Sl, 0);
        }
        if (k == 0) revisar(Sl.out[0][0] == 0.0, "posición 0 en el primer paso");
        if (k == 2) atrasos_paso1 = Sl.out[2][0];
#ifdef DAQ_FASE2
        Sa.in[0][0] = Si.out[0][0];
        sfun_daqPicAdc.salidas(&Sa, 0);
        for (unsigned c = 0; c < DAQ_ADC_CANALES; c++) {
            adc_min = fmin(adc_min, Sa.out[0][c]);
            adc_max = fmax(adc_max, Sa.out[0][c]);
        }
#endif
        const EstadoDaq *e = daq_estado(Si.out[0][0]);
        if (e == NULL || (con_escritura && e->dac != daq_voltaje_a_dac(voltaje(k))) ||
            e->salida != con_escritura) {
            dac_ok = false;
        }
        sfun_daqPicInicio.actualizar(&Si, 0);
    }
    sfun_daqPicLeer.salidas(&Sl, 0);
    printf("  posición %.0f, errores %.0f, atrasos %.0f\n", Sl.out[0][0], Sl.out[1][0], Sl.out[2][0]);
    revisar(Se.error == NULL && Sl.error == NULL, "Escribir y Leer aceptan la llave de Inicio");
    revisar(dac_ok, con_escritura ? "el voltaje de cada paso llega al estado antes de transferir"
                                  : "sin Escribir la salida queda deshabilitada");
    revisar(atrasos_paso1 == 0.0, "la pausa de inicialización no cuenta como atraso");
    revisar(Sl.out[1][0] == 0.0, "sin errores (la vigilancia de la pausa no cuenta)");
#ifdef DAQ_FASE2
    printf("  ADS8343: %.3f a %.3f V, último CH0..CH3 = %.3f %.3f %.3f %.3f V\n", adc_min, adc_max,
           Sa.out[0][0], Sa.out[0][1], Sa.out[0][2], Sa.out[0][3]);
    revisar(Sa.error == NULL, "daqPicAdc acepta la llave de Inicio");
    revisar(adc_min >= -0.001 && adc_max <= 3.301, "los cuatro canales en [0, 3.3] V");
    sfun_daqPicAdc.terminar(&Sa);
#endif
    const double llave = Si.out[0][0];
    sfun_daqPicEscribir.terminar(&Se);
    sfun_daqPicLeer.terminar(&Sl);
    sfun_daqPicInicio.terminar(&Si);
    revisar(Si.pwork[0] == NULL, "mdlTerminate de Inicio libera el estado");
    (void)llave;
}

static double segundos()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + 1e-9 * t.tv_nsec;
}

/* initializePic, escribirPic y leerPic conectados como en MergedPic.slx: sin
 * parámetros, llave en la entrada 2 de escribirPic, una sola salida en leerPic
 * y el periodo heredado del solver de paso fijo (0.001 s), que Simulink
 * resuelve como tiempo continuo porque no hay bloques discretos. */
static void prueba_anteriores(int pasos)
{
    printf("initializePic + escribirPic + leerPic (interfaz anterior), %d pasos a 1 kHz\n", pasos);
    SimStruct Si, Se, Sl;
    preparar(sfun_initializePic, Si, 0, 0);
    preparar(sfun_escribirPic, Se, 0, 0);
    preparar(sfun_leerPic, Sl, 0, 0);
    revisar(Si.nin == 0 && Si.nout == 1 && Se.nin == 2 && Se.nout == 0 &&
            Sl.nin == 1 && Sl.nout == 1, "puertos como los bloques anteriores");
    revisar(Si.ts == INHERITED_SAMPLE_TIME && Se.ts == INHERITED_SAMPLE_TIME &&
            Sl.ts == INHERITED_SAMPLE_TIME, "periodos heredados");

    Si.ts = 0.0;
    Si.paso_variable = true;
    sfun_initializePic.inicio(&Si);
    revisar(Si.error != NULL, "initializePic rechaza un solver de paso variable");
    sfun_initializePic.terminar(&Si);
    Si.error = NULL;
    Si.paso_variable = false;
    Si.paso_fijo = 0.001;

    sfun_initializePic.inicio(&Si);
    revisar(Si.error == NULL, Si.error ? Si.error : "mdlStart sin error");
    if (Si.error) { sfun_initializePic.terminar(&Si); return; }
    usleep(300000);

    /* La llave en la entrada 1 (el orden de daqPicEscribir) debe rechazarse */
    sfun_initializePic.salidas(&Si, 0);
    Se.in[0][0] = Si.out[0][0];
    Se.in[1][0] = 0.5;
    sfun_escribirPic.salidas(&Se, 0);
    revisar(Se.error != NULL, "escribirPic rechaza la llave en la entrada 1");
    Se.error = NULL;

    bool dac_ok = true;
    double errores = -1, atrasos = -1, atrasos_paso1 = -1;
    const double t0 = segundos();
    for (int k = 0; k < pasos; k++) {
        sfun_initializePic.salidas(&Si, 0);
        Se.in[0][0] = voltaje(k);
        Se.in[1][0] = Sl.in[0][0] = Si.out[0][0];
        sfun_escribirPic.salidas(&Se, 0);
        sfun_leerPic.salidas(&Sl, 0);
        if (k == 0) revisar(Sl.out[0][0] == 0.0, "posición 0 en el primer paso");
        const EstadoDaq *e = daq_estado(Si.out[0][0]);
        if (e == NULL || e->dac != daq_voltaje_a_dac(voltaje(k)) || !e->salida) {
            dac_ok = false;
        }
        sfun_initializePic.actualizar(&Si, 0);
        if (e != NULL) { errores = e->errores; atrasos = e->atrasos; }
        if (k == 1) atrasos_paso1 = atrasos;
    }
    const double duracion = segundos() - t0;
    printf("  posición %.0f, errores %.0f, atrasos %.0f, %.3f s\n",
           Sl.out[0][0], errores, atrasos, duracion);
    revisar(Se.error == NULL && Sl.error == NULL, "escribirPic y leerPic aceptan la llave");
    revisar(dac_ok, "el voltaje de la entrada 1 llega al estado antes de transferir");
    revisar(atrasos_paso1 == 0.0, "la pausa de inicialización no cuenta como atraso");
    revisar(errores == 0.0, "sin errores (la vigilancia de la pausa no cuenta)");
    revisar(duracion > 0.98 * pasos * 0.001, "sincronizado con el reloj al periodo del solver");
    sfun_escribirPic.terminar(&Se);
    sfun_leerPic.terminar(&Sl);
    sfun_initializePic.terminar(&Si);
    revisar(Si.pwork[0] == NULL, "mdlTerminate de initializePic libera el estado");
}

int main(int argc, char **argv)
{
    int pasos = 10000;
    bool sin_tarjeta = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-sin-tarjeta")) sin_tarjeta = true;
        else pasos = atoi(argv[i]);
    }
#ifdef DAQ_FASE2
    printf("FASE 2: trama de %u bytes, firmware %s\n", (unsigned)DAQ_TRAMA_LEN, DAQ_FIRMWARE);
    prueba_adc_sin_tarjeta();
#endif
    if (sin_tarjeta) {
        printf(fallas ? "\n%d FALLAS\n" : "\nTODO CORRECTO (sin tarjeta)\n", fallas);
        return fallas != 0;
    }
#ifndef DAQ_FASE2
    prueba_daqpic(pasos);
#endif
    prueba_bloques(pasos, true);
    prueba_bloques(pasos / 10, false);
    prueba_anteriores(pasos);
    printf(fallas ? "\n%d FALLAS\n" : "\nTODO CORRECTO\n", fallas);
    return fallas != 0;
}
