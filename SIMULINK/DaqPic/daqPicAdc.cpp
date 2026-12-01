/*
 * daqPicAdc: los cuatro canales del ADS8343 (fase 2) a partir de la llave de
 * daqPicInicio o de initializePic (ver daq_bloques.h). Como daqPicLeer, no
 * usa el FT2232H: entrega los códigos que recibió daqPicInicio en la
 * transferencia del paso anterior, convertidos a voltaje.
 *
 * Entrada:    llave de daqPicInicio (o de initializePic).
 * Salida:     vector de 4 elementos, CH0 a CH3 [V] contra GND, de 0 a 3.3 V.
 * Parámetros: VREF [mV] y COM [mV], los voltajes medidos en el nodo del
 *             divisor (terminales 8 y 6 del ADS8343); 1650 y 1650 si no se
 *             han medido.
 *
 * Cada canal es V = (COM + código * VREF / 32768) / 1000 (daq_adc_a_mv). El
 * dsPIC convierte un canal por vuelta de su lazo principal, así que los cuatro
 * pueden venir de conversiones consecutivas, separadas unos 50 us.
 *
 * Sólo existe en la fase 2: compilar('fase2') lo genera en la carpeta fase2,
 * junto con los demás bloques compilados para la trama de 16 bytes.
 */
#ifndef DAQ_FASE2
#error "daqPicAdc es un bloque de la fase 2: compilar con -DDAQ_FASE2 (compilar('fase2'))"
#endif

#ifndef S_FUNCTION_NAME
#define S_FUNCTION_NAME  daqPicAdc
#endif
#define S_FUNCTION_LEVEL 2

#include "simstruc.h"
#include "daq_bloques.h"

#define PARAM_VREF  0
#define PARAM_COM   1
#define NUM_PARAMS  2

#define MDL_CHECK_PARAMETERS
static void mdlCheckParameters(SimStruct *S)
{
    const mxArray *vref = ssGetSFcnParam(S, PARAM_VREF);
    const mxArray *com = ssGetSFcnParam(S, PARAM_COM);

    /* En el montaje VREF y COM van al nodo de 1.65 V; se acepta un intervalo
     * amplio para no rechazar un divisor distinto, pero no un valor que
     * claramente esté en V y no en mV. */
    if (!mxIsDouble(vref) || mxGetNumberOfElements(vref) != 1 ||
        !(mxGetScalar(vref) >= 100.0 && mxGetScalar(vref) <= 3300.0)) {
        ssSetErrorStatus(S, DAQ_NOMBRE ": VREF debe ser un escalar en mV, de 100 a 3300.");
        return;
    }
    if (!mxIsDouble(com) || mxGetNumberOfElements(com) != 1 ||
        !(mxGetScalar(com) >= 0.0 && mxGetScalar(com) <= 3300.0)) {
        ssSetErrorStatus(S, DAQ_NOMBRE ": COM debe ser un escalar en mV, de 0 a 3300.");
        return;
    }
}

static void mdlInitializeSizes(SimStruct *S)
{
    ssSetNumSFcnParams(S, NUM_PARAMS);
#if defined(MATLAB_MEX_FILE)
    if (ssGetNumSFcnParams(S) != ssGetSFcnParamsCount(S)) {
        return;
    }
    mdlCheckParameters(S);
    if (ssGetErrorStatus(S) != NULL) {
        return;
    }
#endif
    ssSetSFcnParamTunable(S, PARAM_VREF, SS_PRM_NOT_TUNABLE);
    ssSetSFcnParamTunable(S, PARAM_COM, SS_PRM_NOT_TUNABLE);

    if (!ssSetNumInputPorts(S, 1)) return;
    ssSetInputPortWidth(S, 0, 1);
    ssSetInputPortDataType(S, 0, SS_DOUBLE);
    ssSetInputPortComplexSignal(S, 0, COMPLEX_NO);
    ssSetInputPortDirectFeedThrough(S, 0, 1);
    ssSetInputPortRequiredContiguous(S, 0, 1);

    if (!ssSetNumOutputPorts(S, 1)) return;
    ssSetOutputPortWidth(S, 0, DAQ_ADC_CANALES);
    ssSetOutputPortDataType(S, 0, SS_DOUBLE);
    ssSetOutputPortComplexSignal(S, 0, COMPLEX_NO);

    ssSetNumContStates(S, 0);
    ssSetNumDiscStates(S, 0);
    ssSetNumSampleTimes(S, 1);
    ssSetOptions(S, SS_OPTION_EXCEPTION_FREE_CODE | SS_OPTION_DISALLOW_CONSTANT_SAMPLE_TIME);
}

static void mdlInitializeSampleTimes(SimStruct *S)
{
    ssSetSampleTime(S, 0, INHERITED_SAMPLE_TIME);
    ssSetOffsetTime(S, 0, 0.0);
}

static void mdlOutputs(SimStruct *S, int_T tid)
{
    (void)tid;
    if (ssIsMinorTimeStep(S)) {
        return;
    }

    const EstadoDaq *e = daq_estado(*ssGetInputPortRealSignal(S, 0));
    if (e == NULL) {
        ssSetErrorStatus(S, DAQ_NOMBRE ": la entrada debe conectarse a la salida de daqPicInicio "
                            "o initializePic compilados para la fase 2 (compilar('fase2')).");
        return;
    }

    const double vref = mxGetScalar(ssGetSFcnParam(S, PARAM_VREF));
    const double com = mxGetScalar(ssGetSFcnParam(S, PARAM_COM));
    real_T *v = ssGetOutputPortRealSignal(S, 0);
    for (unsigned i = 0; i < DAQ_ADC_CANALES; i++) {
        v[i] = daq_adc_a_mv(e->adc[i], vref, com) * 1e-3;
    }
}

static void mdlTerminate(SimStruct *S)
{
    (void)S;
}

#ifdef MATLAB_MEX_FILE
#include "simulink.c"
#else
#include "cg_sfun.h"
#endif
