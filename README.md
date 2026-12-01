# DAQ-SPI

Tarjeta de adquisición de datos de bajo costo, funcionalmente equivalente a
una tarjeta tipo Quanser, basada en el microcontrolador dsPIC33CK64MC105
(Curiosity Nano). El sistema se controla en tiempo real desde Simulink mediante
un puente USB–SPI FT2232H y ofrece una salida analógica de ±2.5 V (de 0 a 3.3 V en el DAC) y la lectura
de un encoder en cuadratura.

## Arquitectura

![Arquitectura del sistema](docs/arquitectura.png)

En la PC, el modelo de Simulink invoca S-Functions en C++ que utilizan la
biblioteca libMPSSE-SPI de FTDI para operar el FT2232H como maestro SPI. El
dsPIC actúa como esclavo de este bus: recibe el valor que debe escribirse en el
DAC y devuelve la posición del encoder. Internamente, el dsPIC emplea tres
periféricos:

| Periférico | Función |
|---|---|
| SPI1 (esclavo) | Enlace con el FT2232H |
| SPI2 (maestro) | Escritura al DAC8554 |
| QEI1 | Conteo de pulsos del encoder del motor |

El reloj del microcontrolador proviene del oscilador interno FRC de 8 MHz. Los
firmwares anteriores lo usan sin PLL (F<sub>osc</sub> = 8 MHz,
F<sub>cy</sub> = 4 MHz); `dsPicDaq` activa el PLL primario
(F<sub>osc</sub> = 100 MHz, F<sub>cy</sub> = 50 MHz).

### Convertidor digital-analógico

La salida analógica la genera un DAC8554 de Texas Instruments, convertidor de
cuatro canales y 16 bits con interfaz serial, en encapsulado TSSOP-16 montado
sobre un adaptador a DIP PA0017C de Proto-Advantage (SSOP-16, paso de 0.65 mm). El dsPIC actúa como maestro de este dispositivo
a través de SPI2, que es un enlace unidireccional: sólo se utilizan las líneas
de reloj (`SCLK`), datos (`DIN`) y sincronía (`SYNC`).

El DAC se alimenta de la terminal VTG (3.3 V) de la Curiosity Nano, que es
también su referencia: AVDD, IOVDD y VREFH (terminales 4, 12 y 3) van a VTG,
y VREFL y GND (terminales 5 y 6) a GND. El intervalo de ±2.5 V ocupa toda la
escala del DAC, `valor = 13107 · (V + 2.5)` (`DAQ_VREF` = 2.5 en
`protocolo/daq_protocolo.h`). Con VREFH en 3.3 V, `VOUTA = 0.66 · (V + 2.5)`,
de 0 a 3.3 V, con 1.65 V para 0 V. Sin esa alimentación, el DAC queda alimentado
a medias a través de la entrada `SYNC` (que el dsPIC mantiene en alto), no
acepta escrituras y `VOUTA` permanece en 0 V.

En reposo (arranque del dsPIC, inicio y fin de la simulación, salida
deshabilitada y vigilancia) el DAC recibe el código de 0 V de la escala
(medio rango, 32767), con el que el multímetro marca 1.65 V en `VOUTA`.

Cada actualización consiste en una trama de 24 bits enmarcada por `SYNC` en
nivel bajo: un byte de control seguido del código de 16 bits recibido desde la
PC. El byte de control `0x10` selecciona la dirección 0 (`A1 = A0 = 0`), el
canal A y el modo de actualización inmediata de un solo canal, por lo que la
salida utilizada es `VOUTA`. Los canales B, C y D no se emplean.

### Convertidor analógico-digital (en pruebas)

Las entradas analógicas las dará un ADS8343 de Texas Instruments, convertidor
de cuatro canales y 16 bits en encapsulado SSOP-16 (sirve el mismo adaptador
PA0017C). Se prueba de dos maneras:

- **Aislado:** el proyecto
  `MPLAB/Melody Example ADCC_Examples_Original.X/Melody Example ADCC_Examples_Original.X/Melody Example ADCC_Examples_Original.X`
  lee los cuatro canales y los envía por UART1 (RC10). Ahí `CS` va en RB10.
- **En el enlace (fase 2):** `MPLAB/dsPicDaq.X/compilar.sh fase2` genera
  `MPLAB/dsPicDaqFase2.hex`, que es `dsPicDaq` más el ADC, con trama de 16
  bytes; `prueba_enlace_fase2` imprime los canales en mV y
  `visor_enlace_fase2` (`make -C herramientas/visor_enlace fase2`) los
  muestra en vivo y los grafica en el Scope. Ahí `CS` va en
  **RB7**. La fase 1 (`dsPicDaq.hex`, Simulink, visor) no cambia. El
  procedimiento está en [PRUEBAS.md](PRUEBAS.md#5-fase-2-enlace-con-el-ads8343).

Comparte SCK2 (RB0) y SDO2 (RB2) con el DAC, entrega el resultado por SDI2
(RB1) y tiene su propio `CS` (RB10 en la prueba aislada; RB7 en la fase 2,
porque en `dsPicDaq` RB10 es SS1). El ADS8343 toma DIN en el
flanco de subida (`CKE = 1`) y el DAC8554 en el de bajada (`CKE = 0`), por lo
que el modo de SPI2 se cambia antes de cada transferencia.

Se alimenta de VTG (terminales 1 y 9; GND en 10 y 11, `SHDN` en 7 a VTG).
VREF (terminal 8) y COM (terminal 6) van a 1.65 V, obtenidos de VTG con un
divisor de dos resistencias de 56 kΩ y un capacitor de 1 µF del nodo a GND
(no van a GND); la hoja de datos limita VREF a VCC/2. El voltaje medido en el
nodo se escribe en `ADS8343_VREF_MV` y `ADS8343_COM_MV` del `main.c` de la
prueba. Ver la sección del ADS8343 en `docs/informe.pdf`. Con esa
referencia cada canal (CH0 a CH3, terminales 2 a 5) mide de 0 a 3.3 V contra
GND. Cada conversión es una trama de 32 relojes: el byte de control
(`0x97`, `0xD7`, `0xA7` y `0xE7` para CH0 a CH3, con reloj externo), un ciclo
de `BUSY` y los 16 bits del resultado en complemento a dos (`0x8000` = 0 V,
`0x0000` = 1.65 V, `0x7FFF` = 3.3 V).

## Conexiones

| Señal | dsPIC | FT2232H | DAC8554 |
|---|---|---|---|
| SCK1 (entrada) | RB13 | AD0 (SCK) | |
| SDI1 | RB14 | AD1 (MOSI) | |
| SDO1 | RB11 | AD2 (MISO) | |
| SS1 | RB10 | AD3 (CS) | |
| SCK2 | RB0 | | pin 10 |
| SDO2 | RB2 | | pin 11 |
| SYNC (GPIO) | RB4 | | pin 9 |
| VTG (3.3 V) | VTG | | pins 3, 4 y 12 |
| QEI A / B | RB8 / RB9 | | |
| LED0 | RD10 | | |
| GND | GND | GND | pins 5 y 6 |
| A0, A1, LDAC, ENABLE | | | pins 13, 14, 15 y 16 a GND |

Las terminales 13 a 16 del DAC8554 son entradas lógicas y deben ir a GND: A1 y
A0 forman la dirección del dispositivo, que debe coincidir con la del byte de
control (`0x10`, dirección 0), ENABLE es activa en bajo y LDAC no se usa. Si
quedan al aire, el DAC descarta las tramas y `VOUTA` se queda en un valor fijo
(se observaron 0.5 V).

El cable de GND entre la Curiosity Nano (terminal GND junto a RB10) y la
tarjeta del FT2232H es necesario. Sin él, la única referencia común de las
señales del SPI es la tierra de los cables USB y aparecen pulsos falsos en
`CS`: INT1 los toma como fin de trama y rearma la respuesta a mitad de la
transferencia. Con cada tarjeta en un puerto distinto de la PC fallaba el
0.7 % de las transferencias (`resultados/2026-10-05_pll`); con ambas en un
mismo hub, el 0.025 % con `visor_enlace` (`resultados/2026-10-06_dock`). Con
el cable no hubo errores (`resultados/2026-10-06_gnd`).

## Protocolo de comunicación

El FT2232H opera a 1 MHz en modo SPI 0, con `CS` activo en bajo en `DBUS3` y
un *latency timer* de 1 ms. En la versión actual, la escritura y la lectura se
realizan como transacciones independientes.

### Escritura (PC → dsPIC)

Cada transacción consta de tres bytes:

| Byte | Contenido |
|---|---|
| 0 | Encabezado `0xAA` |
| 1 | Valor del DAC, byte alto |
| 2 | Valor del DAC, byte bajo |

El voltaje solicitado se convierte según `valor = 13107 · (V + 2.5)`, de modo
que −2.5 V, 0 V y +2.5 V corresponden a 0, 32767 y 65535, respectivamente. El
dsPIC retransmite el valor al DAC precedido del byte de comando `0x10`.

### Lectura (dsPIC → PC)

La PC lee doce bytes y localiza en ellos la secuencia siguiente:

| Byte | Contenido |
|---|---|
| 0–1 | Encabezado `0xAA 0x55` |
| 2–5 | Posición del QEI, `int32` *little-endian* |

## Firmware

El firmware se desarrolló en MPLAB X con MCC y el compilador XC-DSC (o XC16),
usando el pack `dsPIC33CK-MC_DFP`. Se mantienen tres variantes: una que sólo
transmite la posición del encoder, otra que sólo recibe y escribe al DAC, y
`dsPicController`, que integra ambas funciones y es la que se utiliza en
operación normal. `dsPicDaq` implementa el protocolo nuevo descrito en
[Trabajo en curso](#trabajo-en-curso) y se encuentra en validación.

La tarjeta se programa con el depurador integrado de la Curiosity Nano o
copiando el archivo `.hex` a la unidad USB `CURIOSITY` que aparece al
conectarla.

## Software en la PC

El acceso al FT2232H se divide en tres S-Functions que comparten un mismo
*handle*:

| S-Function | Función |
|---|---|
| `initializePic` | Abre el canal SPI y entrega como señal (`uint64`) un apuntador a la estructura `HandleFTDI` |
| `escribirPic` | Recibe un voltaje en el intervalo ±2.5 V y lo transmite al dsPIC |
| `leerPic` | Obtiene la posición del encoder |

`HandleFTDI` incluye un mutex del sistema operativo que impide el acceso
simultáneo al dispositivo desde distintos bloques.

Se incluyen los binarios `.mexw64` para Windows de 64 bits. Para recompilarlos
se ejecuta, desde MATLAB y en el directorio del modelo, una instrucción de la
forma:

```matlab
mex escribirPic.cpp libmpsse.lib
```

Las bibliotecas `libmpsse.dll` y `msvcr120.dll` deben encontrarse en el mismo
directorio que el modelo, y es necesario instalar el driver CDM de FTDI
(v2.12.36.4) incluido en el repositorio.

## Limitaciones conocidas

Cuando la lectura y la escritura operan simultáneamente, la comunicación se
corrompe. El análisis del firmware y del uso del bus identifica las causas
siguientes:

1. **Uso half-duplex de un bus full-duplex.** La PC ejecuta `SPI_Write` y
   `SPI_Read` por separado. Durante la escritura, el dsPIC desplaza por MISO
   datos del encoder que la PC descarta; durante la lectura, la PC envía bytes
   de relleno que el dsPIC interpreta como datos.
2. **Respuesta sin sincronía con el maestro.** El esclavo escribe la posición
   en la FIFO de transmisión cada vez que hay espacio, sin relación con el
   momento en que la PC lee. Los datos llegan desfasados y desalineados.
3. **Espera activa en el lazo principal.** La escritura en SPI1 bloquea
   mientras la FIFO de transmisión esté llena, condición que sólo cambia cuando
   el maestro genera reloj. Durante ese tiempo no se atiende la recepción.
4. **Desbordamiento sin recuperación.** Si la FIFO de recepción se llena, se
   activa `SPIROV`; el driver generado por MCC no limpia la bandera y el módulo
   deja de recibir.
5. **Falta de delimitación de tramas.** El dsPIC no utiliza `CS` para
   identificar el inicio de cada trama y se limita a buscar `0xAA`, valor que
   puede aparecer dentro de los datos.

El mutex de la PC evita el acceso concurrente al FT2232H, pero no interviene en
ninguno de estos fenómenos. Adicionalmente, al terminar la simulación se envía
el valor `0x0000`, que corresponde a −2.5 V y no a 0 V, por lo que el motor
permanece energizado.

## Trabajo en curso

Se sustituye el protocolo actual por una única transferencia full-duplex de
ocho bytes por paso de simulación (`SPI_ReadWrite`), delimitada por `CS` y
protegida con número de secuencia y CRC-8. El análisis, el formato de trama y
el plan de validación se encuentran en [`docs/propuesta.pdf`](docs/propuesta.pdf).

| Etapa | Estado |
|---|---|
| 1. Firmware `dsPicDaq` | Implementado, con PLL (F<sub>cy</sub> = 50 MHz). En la tarjeta, sin errores de encabezado ni reinicios; el 0.7 % de las transferencias falla en el segundo o el último byte, pendiente de revisar con el analizador lógico ([`resultados/2026-10-05_pll`](resultados/2026-10-05_pll)) |
| 2. Programa de prueba en la PC | Implementado (`herramientas/prueba_enlace`); probado en Linux con libftdi1. Pendiente en Windows |
| 3. Bloque de Simulink | Implementado (`SIMULINK/DaqPic`). Pendiente de compilar y ejecutar en MATLAB |
| 4. Pruebas con el motor | Pendiente |

El procedimiento de prueba en la tarjeta se describe en [`PRUEBAS.md`](PRUEBAS.md).
Se incluyen el firmware compilado (`MPLAB/dsPicDaq.hex`) y el programa de
prueba compilado para Windows de 64 bits.

El formato de trama está definido en un solo lugar,
[`protocolo/daq_protocolo.h`](protocolo/daq_protocolo.h), que comparten el
firmware y el software de la PC. Sus pruebas (`protocolo/prueba_protocolo.c`)
se ejecutan sin hardware e incluyen un modelo del esclavo que reproduce el
retardo de una trama en la respuesta.

### Firmware `dsPicDaq`

SPI1 opera como esclavo en modo de buffer estándar. Dos canales DMA mueven los
datos entre SPI1 y la RAM durante la transferencia: DMA0 recibe, disparado por
el evento de buffer de recepción lleno (`CHSEL = 0x02`), y DMA1 transmite,
disparado por el evento de buffer de transmisión vacío (`CHSEL = 0x03`). La
FIFO del modo mejorado no se utiliza porque en este dispositivo tiene cuatro
niveles en 8 bits, insuficientes para una trama completa.

`CS` (RB10) se asigna mediante PPS tanto a `SS1` como a `INT1`. La interrupción
del flanco de subida valida la trama, reinicia SPI1 (lo que vacía los buffers y
borra `SPIROV`), muestrea el QEI, construye la respuesta siguiente y vuelve a
programar el DMA. El lazo principal sólo escribe al DAC8554 cuando el valor
cambia. La terminal RD10 (LED0) permanece en alto durante la interrupción, lo
que permite medir su duración con un analizador lógico. Timer1 actúa como temporizador de vigilancia: si transcurren 50 ms sin
una trama válida, el DAC se lleva al reposo y se reporta en el byte `status`.

El proyecto se compila con optimización `-O1` para acortar la interrupción de
fin de trama, que determina el intervalo mínimo entre tramas.

El reloj se eleva con el PLL a F<sub>cy</sub> = 50 MHz (`reloj.c`; MCC
genera la configuración sin PLL y en `config_bits.c` se habilita el cambio de
reloj). Con el reloj original de 4 MHz la interrupción de fin de trama tardaba
alrededor de 100 µs y el SPI esclavo no alcanzaba a presentar a tiempo el
primer bit de cada byte a 1 MHz; ver `resultados/2026-10-05/`.

Los cuatro bits altos del byte `status` informan, una sola vez después de
cada arranque, la causa del reinicio (`DAQ_REINICIO_*` en
`daq_protocolo.h`): encendido, MCLR, watchdog o el tipo de trampa. Los
manejadores de trampas de MCC ejecutan `reset` en compilación de producción;
`reinicio.c` sustituye `TRAPS_halt_on_error` para guardar el código de la
trampa en RAM persistente antes del reset.

En Linux el firmware se compila sin MPLAB X con
`MPLAB/dsPicDaq.X/compilar.sh` (XC-DSC y el pack `dsPIC33CK-MC_DFP`), que
deja el resultado en `MPLAB/dsPicDaq.hex`.

Antes de integrarlo con Simulink deben verificarse en la tarjeta, con el
programa de prueba y un analizador lógico:

- que el canal de transmisión entregue los ocho bytes sin repeticiones ni
  omisiones, en particular el segundo byte, cuyo disparo depende de si el
  evento del SPI se detecta por flanco o por nivel;
- la duración de la interrupción de fin de trama, medida entre el flanco de
  subida de `CS` y el término de la rutina;
- la ausencia de errores en al menos 100 000 tramas consecutivas.

### Programa de prueba

`herramientas/prueba_enlace` envía tramas sin Simulink y contabiliza los
errores de encabezado, CRC y número de secuencia, así como los que reporta el
dsPIC. Mide también la duración de cada transferencia. Por omisión la salida
analógica permanece en reposo (`VOUTA` = 1.65 V); la opción `-salida` genera una rampa de ±1 V para
verificarla con osciloscopio. Las instrucciones de compilación se encuentran
en el encabezado del archivo.

El programa compila en Windows con libMPSSE-SPI (`compilar.bat`) y en Linux
con libftdi1 (`make`; en Fedora requiere `libftdi-devel`). El núcleo de la
prueba (apertura del canal, clasificación de respuestas, contadores y
registro CSV) está en `herramientas/comun/enlace_prueba.h`, que comparte con
el visor; `herramientas/comun/mpsse_linux.h` implementa sobre libftdi1 el
subconjunto de libMPSSE-SPI que se usa en Linux. El FT2232H de la tarjeta
tiene la EEPROM reprogramada como `2099:0001`; en Linux,
`herramientas/prueba_enlace/70-daq-spi.rules` da acceso al dispositivo sin
`sudo`. Con `-registro` se guarda cada trama en un CSV, del que
`herramientas/reporte/reporte.py` genera un reporte en PDF.

### Bloque de Simulink

`SIMULINK/DaqPic` contiene la S-Function `daqPic`, que sustituye a
`initializePic`, `leerPic` y `escribirPic`. El bloque abre el FT2232H, ejecuta
una transferencia por paso y, al terminar la simulación, deja la salida en
reposo (`VOUTA` = 1.65 V). Al iniciar verifica que el dsPIC responda con el protocolo nuevo.

| Puerto | Señal |
|---|---|
| Entrada | Voltaje de salida [V], saturado a ±2.5 V |
| Salida 1 | Posición del encoder [cuentas], relativa al inicio de la simulación |
| Salida 2 | Errores de comunicación acumulados |
| Salida 3 | Pasos atrasados respecto al tiempo real |

Sus parámetros son el periodo de muestreo y la sincronización con el reloj de
la PC. La transferencia se realiza en la actualización del bloque, con el
voltaje del paso actual, y la posición recibida se entrega en el paso
siguiente. Así el bloque no tiene transmisión directa y puede emplearse en
lazo cerrado sin generar lazos algebraicos; el retardo total del lazo es de
dos periodos. `compilar.m` genera los archivos MEX y `crear_modelo.m`
construye un modelo de prueba.

#### Versión en tres bloques

Para los modelos que separan la inicialización, la escritura y la lectura,
como los anteriores, la misma carpeta contiene `daqPicInicio`,
`daqPicEscribir` y `daqPicLeer`. Conservan la regla de una sola transferencia
por paso: sólo `daqPicInicio` usa el FT2232H, y en su actualización transfiere
el voltaje que `daqPicEscribir` dejó en el paso y guarda la posición que
entrega `daqPicLeer`. Como Simulink calcula las salidas de todos los bloques
antes de cualquier actualización, el orden entre los bloques no importa. El
estado compartido viaja por la señal *llave* de `daqPicInicio`
(`daq_bloques.h`).

| Bloque | Parámetros | Entradas | Salidas |
|---|---|---|---|
| `daqPicInicio` | periodo de muestreo, tiempo real (0/1) | — | llave |
| `daqPicEscribir` | — | llave; voltaje [V] | — |
| `daqPicLeer` | — | llave | posición, errores, atrasos |

El voltaje se envía en cada paso, aunque no cambie, y sin `daqPicEscribir` la
salida queda deshabilitada. La posición tiene el mismo retardo de dos periodos
que con `daqPic`. `crear_modelo_bloques.m` construye el modelo de prueba
equivalente. Ninguna de las dos versiones debe combinarse con la otra ni con
los bloques anteriores en el mismo modelo.

#### Bloques con los nombres anteriores

`initializePic`, `escribirPic` y `leerPic` (en la misma carpeta) son los tres
bloques anteriores con la lógica de `daqPicInicio`, `daqPicEscribir` y
`daqPicLeer`, para usar sin cambios los modelos existentes (`MergedPic.slx`,
`ReadPicModificado.slx`, `WritePicModificado.slx`): mismos nombres, sin
parámetros y con los puertos en el mismo orden. Se compilan desde el mismo
código fuente con `DAQ_INTERFAZ_ANTERIOR`.

| Bloque | Entradas | Salidas |
|---|---|---|
| `initializePic` | — | llave |
| `escribirPic` | voltaje [V]; llave | — |
| `leerPic` | llave | posición |

`initializePic` hereda el periodo del modelo, que debe usar un solver de paso
fijo, y siempre se sincroniza con el reloj de la PC. Como `leerPic` sólo
entrega la posición, `initializePic` escribe en la ventana de comandos, al
terminar la simulación, los pasos, los errores de comunicación y los pasos
atrasados. Para que MATLAB use estos bloques y no los anteriores, la simulación
debe ejecutarse con `SIMULINK/DaqPic` como carpeta actual.

`herramientas/arnes_simulink` ejecuta los cuatro bloques en Linux, sin MATLAB,
contra la tarjeta: los llama en el orden de Simulink, con una pausa de 300 ms
antes del primer paso, y verifica puertos, periodos, llaves inválidas, el
voltaje de cada paso, la ausencia de errores y de atrasos por la
inicialización, y la liberación del estado (`make -C herramientas/arnes_simulink
correr`).

Para la fase 2 (ADS8343), `compilar('fase2')` genera los mismos bloques para
la trama de 16 bytes en `SIMULINK/DaqPic/fase2`, más `daqPicAdc`, que entrega
los cuatro canales en V; `crear_modelo_fase2.m` construye su modelo de prueba
y `make -C herramientas/arnes_simulink correr-fase2` los prueba en Linux. El
procedimiento está en [PRUEBAS.md](PRUEBAS.md#con-simulink).
