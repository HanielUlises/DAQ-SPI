# Pruebas en la tarjeta (Windows 11)

Procedimiento para validar en el hardware el firmware `dsPicDaq`, el programa
de prueba y el bloque `daqPic`, conforme al plan de validación de
[`docs/propuesta.pdf`](docs/propuesta.pdf). Los pasos deben ejecutarse en
orden: cada uno supone que el anterior terminó sin errores.

## Requisitos

- Driver CDM de FTDI instalado (`DRIVER FTDI/`). En el Administrador de
  dispositivos deben aparecer dos *USB Serial Converter* al conectar el
  FT2232H.
- MATLAB/Simulink con un compilador de C++ configurado para MEX (el mismo con
  el que se compilaron las S-Functions actuales).
- Conexiones según la tabla del [README](README.md#conexiones), incluido el
  cable de GND entre la Curiosity Nano y la tarjeta del FT2232H. Sin ese
  cable el enlace depende de cómo se conecten los USB: con cada tarjeta en un
  puerto distinto de la PC, alrededor del 0.7 % de las transferencias falla.
- Recomendado: analizador lógico con cinco canales y osciloscopio.

**Seguridad.** En los pasos 1 y 2 la salida analógica permanece en reposo
(0 V, 1.65 V en `VOUTA`). El paso 3 genera una rampa de ±1 V y el paso 4 una senoidal de 0.5 V, por lo que
el motor se mueve. En cualquier paso, si la PC deja de enviar tramas durante
50 ms, el dsPIC lleva el DAC al reposo.

## 0. Prueba previa del FT2232H en Linux (opcional)

`prueba_enlace` también compila en Linux con libftdi1 (Fedora:
`libftdi-devel`). El FT2232H de la tarjeta tiene la EEPROM reprogramada como
`2099:0001` ("Custom DAC USB Bridge"), por lo que `ftdi_sio` no lo reclama y
hace falta una regla udev para usarlo sin `sudo` (una sola vez):

```
sudo cp herramientas/prueba_enlace/70-daq-spi.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

```
make -C herramientas/prueba_enlace
herramientas/prueba_enlace/prueba_enlace -lazo
herramientas/prueba_enlace/prueba_enlace -lazo -periodo 1000
```

`-lazo` une MOSI con MISO dentro del FT2232H, así que no requiere el dsPIC:
verifica que el FT2232H opere en modo MPSSE y que cada byte regrese intacto,
y mide la duración de las transferencias. Con el dsPIC conectado, las mismas
opciones de los pasos 2 y 3 funcionan igual que en Windows. Los tiempos
medidos en Linux no sustituyen a los de Windows, porque el driver es otro.

En Linux la Curiosity Nano también se monta como la unidad `CURIOSITY`, por
lo que el firmware se carga igual que en el paso 1, y
`MPLAB/dsPicDaq.X/compilar.sh` lo compila con XC-DSC sin MPLAB X.

## 1. Cargar el firmware

1. Conectar la Curiosity Nano por USB. Aparece la unidad `CURIOSITY`.
2. Copiar [`MPLAB/dsPicDaq.hex`](MPLAB/dsPicDaq.hex) a esa unidad y esperar a
   que termine la programación.

Como alternativa, abrir `MPLAB/dsPicDaq.X` en MPLAB X y ejecutar
*Make and Program Device*.

La terminal RD10 (LED0) se mantiene en alto durante la interrupción de fin de
trama: sin comunicación permanece en bajo y, con tramas a 1 kHz, el LED cambia
de intensidad.

## 2. Prueba del enlace (sin Simulink)

Cerrar en MATLAB cualquier modelo que utilice el FT2232H. En una terminal:

```
cd herramientas\prueba_enlace
prueba_enlace.exe
prueba_enlace.exe -periodo 1000
```

La primera ejecución envía 100 000 tramas tan rápido como lo permite el USB;
la segunda, a 1 kHz, como lo haría Simulink. Ambas deben terminar con
`Resultado: SIN ERRORES`. El programa imprime además la duración mínima, media
y máxima de cada transferencia; conviene registrarla, porque determina el
periodo de muestreo mínimo alcanzable.

### Interpretación de errores

| Síntoma | Causa probable |
|---|---|
| Todas las respuestas con error de encabezado o CRC | Firmware anterior cargado, MISO desconectado o el DMA de transmisión no entrega los bytes |
| Errores de número de secuencia aislados | El dsPIC no terminó de procesar una trama antes de la siguiente |
| El dsPIC reporta errores de longitud | `CS` no delimita tramas de 8 bytes (revisar AD3 → RB10) |
| CRC incorrecto en la PC y, en la respuesta siguiente, longitud incorrecta en el dsPIC | Pulsos falsos en `CS` por falta del cable de GND entre las tarjetas |
| El dsPIC reporta errores de CRC | Ruido en SCK o MOSI |
| El dsPIC reporta vigilancia | Pausas de más de 50 ms en la PC. La que trae la segunda respuesta viene de la inactividad previa a la prueba y no se cuenta |

### Verificación con analizador lógico

Canales: `CS` (RB10), SCK (RB13), MOSI (RB14), MISO (RB11) y RD10. Verificar:

1. Cada intervalo con `CS` en bajo contiene exactamente 8 bytes.
2. MOSI comienza con `A5` y MISO con `5A` en todas las tramas.
3. El segundo byte de MISO es igual al segundo byte de MOSI de la trama
   anterior. Esto confirma que el DMA entrega el segundo byte de la respuesta.
   `prueba_enlace` ya lo comprueba en cada trama (errores de número de
   secuencia): en `resultados/2026-10-06_dock` no hubo ninguno en 200 000
   tramas, por lo que este punto no requiere el analizador.
4. El pulso en RD10 inicia al subir `CS`. Su ancho es la duración de la
   interrupción de fin de trama (se estima en alrededor de 100 µs) y debe ser
   menor que el intervalo mínimo entre tramas.

## 3. Rampa en la salida analógica

```
prueba_enlace.exe -n 10000 -salida
```

Durante unos 10 s se envía una rampa triangular de ±1 V con periodo de 2000
tramas. En el osciloscopio, sobre `VOUTA` (terminal 1 del DAC8554), debe
observarse una señal triangular simétrica entre 0.99 y 2.31 V, alrededor de
1.65 V, el nivel que corresponde a 0 V. Al terminar, la salida regresa al
reposo: 1.65 V en `VOUTA`.

Con multímetro, `-voltaje V` mantiene la salida fija mientras corre la prueba
(al terminar, o tras 50 ms sin tramas, regresa al reposo, 1.65 V en `VOUTA`). `VOUTA` debe ser
`0.66 · (V + 2.5)`:

```
prueba_enlace.exe -n 60000 -periodo 1000 -voltaje -2
```

| Voltaje | `VOUTA` (terminal 1) |
|---|---|
| −2.5 V (también sin prueba en curso) | 0 V |
| −2 V | 0.33 V |
| 0 V | 1.65 V |
| 1 V | 2.31 V |
| 2.5 V | 3.3 V |

Sin prueba en curso, `VOUTA` debe marcar 0 V. Si también marca 0 V con
`-voltaje 0`, el DAC no está alimentado: revisar AVDD e IOVDD (terminales 4 y
12) y VREFH (terminal 3), que deben marcar 3.3 V. Si con `-voltaje 0` no marca
1.65 V, revisar VREFH, VREFL y GND (terminales 3, 5 y 6) y las terminales 13 a 16. Si sin prueba en curso no marca
0 V, la tarjeta tiene un firmware anterior.

## 4. Simulink

En MATLAB:

```matlab
cd SIMULINK/DaqPic
compilar                % genera daqPic, daqPicInicio, daqPicEscribir, daqPicLeer,
                        % initializePic, escribirPic y leerPic
crear_modelo            % genera y abre DaqPicPrueba.slx (un bloque)
crear_modelo_bloques    % genera y abre DaqPicBloquesPrueba.slx (tres bloques)
```

Ejecutar el modelo (10 s). La posición debe seguir a la senoidal aplicada, y
los indicadores `Errores` y `Atrasos` deben permanecer en 0.

Para usar el bloque en otro modelo, copiar el bloque `daqPic` de
`DaqPicPrueba.slx`. Sus parámetros son el periodo de muestreo y la
sincronización con tiempo real; su entrada es el voltaje y sus salidas son la
posición, los errores de comunicación y los pasos atrasados. No requiere
`initializePic` y no debe combinarse con los bloques anteriores en el mismo
modelo. La posición se entrega con un retardo de dos periodos respecto al
voltaje aplicado, lo que debe considerarse en el diseño del controlador.

`DaqPicBloquesPrueba.slx` es el mismo modelo con `daqPicInicio`,
`daqPicEscribir` y `daqPicLeer` (ver el README); se ejecuta igual y sus
indicadores también deben permanecer en 0.

Los modelos anteriores (`MergedPic.slx`, `ReadPicModificado.slx`,
`WritePicModificado.slx`) funcionan con el firmware nuevo sin cambios a través
de `initializePic`, `escribirPic` y `leerPic`, siempre que `SIMULINK/DaqPic` sea
la carpeta actual (si no, MATLAB toma los `.mexw64` anteriores de la carpeta
del modelo). Al terminar, la ventana de comandos debe mostrar 0 errores y 0
pasos atrasados.

Antes de pasar a Windows, los bloques pueden probarse en Linux con
`make -C herramientas/arnes_simulink correr`.

## 5. Fase 2: enlace con el ADS8343

La fase 2 agrega al enlace las cuatro entradas analógicas del ADS8343. Es
una versión **aparte**, para probar; la fase 1 queda igual:

| | Fase 1 (sin cambios) | Fase 2 (prueba) |
|---|---|---|
| Firmware | `MPLAB/dsPicDaq.hex` | `MPLAB/dsPicDaqFase2.hex` |
| Compilar firmware | `MPLAB/dsPicDaq.X/compilar.sh` | `MPLAB/dsPicDaq.X/compilar.sh fase2` |
| Programa de prueba | `prueba_enlace` | `prueba_enlace_fase2` (en Windows, `prueba_enlace_fase2.exe`) |
| Visor (ImGui) | `visor_enlace` (`make`) | `visor_enlace_fase2` (`make fase2`) |
| Trama | 8 bytes | 16 bytes: la respuesta agrega CH0 a CH3 |
| Reporte PDF | `reporte.py` | `reporte.py` (reconoce la trama de 16 bytes) |
| Simulink | `compilar`, carpeta `SIMULINK/DaqPic` | `compilar('fase2')`, carpeta `SIMULINK/DaqPic/fase2`, bloque `daqPicAdc` |

Las dos versiones no se entienden entre sí: los programas `*_fase2` sólo
funcionan con `dsPicDaqFase2.hex` y los demás sólo con `dsPicDaq.hex`. Si se
mezclan, el programa avisa que el dsPIC no respondió.

La trama de la fase 2 es la de la fase 1 con ocho bytes más. La PC envía
`A5 seq DAC_H DAC_L flags 0 … 0 CRC`. El dsPIC responde
`5A seq posición(4) status CH0(2) CH1(2) CH2(2) CH3(2) CRC`, con cada canal
como entero de 16 bits con signo, *little-endian*. En el dsPIC, el lazo
principal convierte un canal por vuelta y atiende el DAC entre conversiones.

### Conexiones

Todo el montaje 1 (DAC8554, FT2232H, encoder) **más** el ADS8343, cableado
igual que en la prueba aislada salvo `CS`:

| ADS8343 (terminal) | Curiosity Nano | Nota |
|---|---|---|
| 16 DCLK | RB0 | el mismo SCK2 del DAC (terminal 10) |
| 14 DIN | RB2 | el mismo SDO2 del DAC (terminal 11) |
| 12 DOUT | RB1 | |
| 15 `CS` | **RB7** | en la prueba aislada iba en RB10, que aquí es el `CS` del FT2232H |
| 13 BUSY | sin conectar | (o en RB3; no se usa) |
| 1, 7 y 9 | 3.3 V | 7 es `SHDN` |
| 10 y 11 | GND | |
| 6 COM y 8 VREF | nodo del divisor | ver `docs/conexiones.pdf` |
| 2 a 5 (CH0 a CH3) | entradas, 0 a 3.3 V | las que no se usen, a GND |

**Error frecuente:** dejar el `CS` del ADC en RB10. RB10 también lleva el
`CS` del FT2232H (AD3), así que los dos `CS` quedarían unidos.

Divisor de VREF y COM: dos resistencias iguales entre 3.3 V y GND, con el
punto medio a las terminales 6 y 8. Con 56 kΩ hace falta el capacitor de
1 µF del nodo a GND. Si no hay capacitor, usa dos resistencias iguales de
1 kΩ a 4.7 kΩ: el ADC carga mucho menos el nodo.

### Pasos

1. Compilar y cargar el firmware (o usar el `.hex` ya generado):

   ```
   MPLAB/dsPicDaq.X/compilar.sh fase2
   cp MPLAB/dsPicDaqFase2.hex /run/media/$USER/CURIOSITY/
   ```

2. Compilar el programa de prueba (genera `prueba_enlace` y
   `prueba_enlace_fase2`):

   ```
   make -C herramientas/prueba_enlace
   ```

3. **El enlace sigue sano.** Con las entradas CH0 a CH3 en GND:

   ```
   herramientas/prueba_enlace/prueba_enlace_fase2 -n 20000 -periodo 1000
   ```

   Debe terminar con `Resultado: SIN ERRORES`, igual que en la fase 1. Cada
   medio segundo imprime una línea como esta:

   ```
     ADC [mV]  CH0      3  CH1     -1  CH2      2  CH3      0   posición 0
   ```

   Con las entradas en GND, los cuatro canales deben marcar cerca de 0 mV.

4. **El ADC mide.** Mide con el multímetro el nodo del divisor (por ejemplo
   1648 mV) y pásalo al programa. Mueve CH0 de GND a 3.3 V mientras corre:

   ```
   herramientas/prueba_enlace/prueba_enlace_fase2 -n 30000 -periodo 1000 -vref 1648 -com 1648
   ```

   CH0 debe pasar de cerca de 0 mV a cerca de 3300 mV y los demás canales
   no deben moverse. Al final se imprime el mínimo, la media y el máximo de
   cada canal.

5. **De la PC al DAC, del DAC al ADC y de regreso a la PC.** Une `VOUTA`
   (terminal 1 del DAC8554) con CH1 (terminal 3 del ADS8343) y fija la
   salida:

   ```
   herramientas/prueba_enlace/prueba_enlace_fase2 -n 10000 -periodo 1000 -voltaje 0
   herramientas/prueba_enlace/prueba_enlace_fase2 -n 10000 -periodo 1000 -voltaje -2
   herramientas/prueba_enlace/prueba_enlace_fase2 -n 10000 -periodo 1000 -voltaje 1
   ```

   CH1 debe marcar lo mismo que el multímetro en `VOUTA` (tabla del paso 3:
   1650, 330 y 2310 mV). Con `-salida` (rampa de ±1 V), CH1 sube y baja
   entre unos 990 y 2310 mV. **Desconecta el motor y la etapa de potencia
   para este paso.**

### Interpretación

| Lectura | Causa probable |
|---|---|
| `el dsPIC no respondió por ninguna interfaz` | El dsPIC tiene `dsPicDaq.hex` y no `dsPicDaqFase2.hex` |
| Errores de enlace | Los mismos casos que en la fase 1 (sección 2) |
| Los cuatro canales fijos en el valor de COM (≈1650 mV), código exactamente 0 (aviso al final) | DOUT siempre en bajo: el ADC no convierte. `CS` no llega de RB7 a la 15, falta DIN (RB2 → 14) o DCLK (RB0 → 16), `SHDN` (7) no está en 3.3 V, o DOUT (12 → RB1) está en corto a GND |
| Los cuatro canales fijos en ≈1650 mV, código exactamente −1 (aviso al final) | DOUT siempre en alto: desconectado de RB1 o en corto a 3.3 V |
| Valores que saltan sin sentido | DOUT (12 → RB1) suelto; RB1 queda al aire |
| Valores corridos unas decenas de mV | `-vref` y `-com` no son los medidos, o divisor de 56 kΩ sin capacitor |
| El DAC deja de responder al activar el ADC | El `CS` del ADC quedó en RB10, o RB4 (`SYNC`) no llega al DAC |

### Reporte

`-registro` funciona igual que en la fase 1 y `herramientas/reporte` reconoce
la trama de 16 bytes: además de lo de siempre, agrega una sección con el
mínimo, la media, el máximo y la desviación estándar de cada canal (en mV, con
los `-vref` y `-com` del comando) y una gráfica de los cuatro canales en el
tiempo. Si todos los códigos son 0 o −1 lo señala en las observaciones.

```
herramientas/prueba_enlace/prueba_enlace_fase2 -n 20000 -periodo 1000 -salida -vref 1648 -com 1648 -registro resultados/AAAA-MM-DD_fase2/lazo_ch1.csv
python3 herramientas/reporte/reporte.py resultados/AAAA-MM-DD_fase2/lazo_ch1.csv
```

### Con el visor

`visor_enlace_fase2` es el visor de siempre (modelo, Scope, contadores,
tramas con error) más las entradas del ADS8343:

- **Panel "Entradas analógicas (ADS8343)"** a la izquierda, siempre
  visible. Muestra cada canal en mV con su barra de 0 a 3.3 V y su código, y
  el mínimo, la media y el máximo desde el inicio. Ahí se escriben VREF y COM
  (los mV medidos en el nodo), incluso con la prueba en curso. Las casillas
  CH0 a CH3 eligen qué canales se grafican. Si el ADC no convierte o el dsPIC
  tiene el firmware equivocado, el panel lo dice.
- **Display "Entradas analógicas ADS8343 [mV]"** en el Scope, con escala
  fija de 0 a 3.3 V (Escalar Y la ajusta a los datos) y el eje de tiempo
  ligado a los demás.
- **To Workspace** agrega `ch0` a `ch3` en mV al `.mat` o `.csv`.

```
make -C herramientas/visor_enlace fase2
herramientas/visor_enlace/visor_enlace_fase2 -periodo 1000 -vref 1648 -com 1648
herramientas/visor_enlace/visor_enlace_fase2 -simulado -periodo 1000    # sin hardware
```

Los pasos 3 a 5 se hacen igual desde el visor: Iniciar, mover la entrada o
habilitar la salida y mirar el display. Para el paso 5 (VOUTA unida a CH1),
con la fuente en rampa y la salida habilitada, CH1 debe seguir a `u`:
`VOUTA = 0.66 (u + 2.5)`. En `-simulado`, CH0 es una senoidal de 0.5 Hz, CH1
sigue a la salida del DAC, CH2 está en GND y CH3 en 3.3 V.

En la fase 2 el mapa de bits no puede predecir los bytes del ADC; un bit
erróneo en ellos aparece como diferencia en el byte del CRC.

### Con Simulink

Los bloques de la sección 4 se compilan para la trama de 16 bytes en la
subcarpeta `SIMULINK/DaqPic/fase2`, junto con `daqPicAdc`, que entrega los
cuatro canales del ADS8343 en V (vector de 4 elementos). `daqPicAdc` toma la
llave de `daqPicInicio` (o de `initializePic`) igual que `daqPicLeer`, y sus
parámetros son VREF y COM en mV, los medidos en el nodo del divisor. Los
canales tienen el mismo retardo que la posición: llegan con la transferencia
del paso anterior. `daqPic`, el bloque único, no tiene versión de la fase 2.

```
>> cd SIMULINK/DaqPic
>> compilar('fase2')      % genera los .mexw64 en SIMULINK/DaqPic/fase2
>> crear_modelo_fase2     % pasa a la carpeta fase2, genera y abre DaqPicFase2Prueba.slx
```

Los bloques de las dos fases se llaman igual y cada uno sólo funciona con su
firmware: el modelo de la fase 2 debe simularse con `SIMULINK/DaqPic/fase2`
como carpeta actual (`crear_modelo_fase2` lo deja así) y con
`dsPicDaqFase2.hex` en el dsPIC. Si se mezclan, `daqPicInicio` avisa que el
dsPIC no respondió con el protocolo esperado, y `daqPicAdc` o `daqPicLeer`
rechazan la llave de un `daqPicInicio` de la otra fase.

`DaqPicFase2Prueba.slx` aplica una senoidal de 1 V y 0.5 Hz durante 10 s
(**desconectar el motor y la etapa de potencia**). Con VOUTA unida a CH1, el
Scope "ADS8343 [V]" debe mostrar CH1 sobre la curva "VOUTA esperado"
(0.99 a 2.31 V); los canales en GND, en 0 V. `Errores` y `Atrasos` deben
quedar en 0. Los canales quedan en la variable `adc` del workspace.

Antes de pasar a Windows, los bloques de la fase 2 se prueban en Linux con
`make -C herramientas/arnes_simulink correr-fase2` (con la tarjeta y
`dsPicDaqFase2.hex`). Sin la tarjeta,
`herramientas/arnes_simulink/arnes_fase2 -sin-tarjeta` verifica sólo
`daqPicAdc`: puertos, llaves inválidas o de la fase 1 y la conversión a V.

Para volver a la fase 1, cargar `MPLAB/dsPicDaq.hex` y usar `prueba_enlace`
y los bloques de `SIMULINK/DaqPic`.

## Regresar al firmware anterior

Copiar `MPLAB/dsPicController.X/dist/default/production/dsPicController.X.production.hex`
a la unidad `CURIOSITY`. Los bloques anteriores compilados en `MergedPic`,
`ReadPicModificado` y `WritePicModificado` sólo funcionan con ese firmware.

## Resultados a registrar

- Salida completa de `prueba_enlace.exe` en ambas ejecuciones del paso 2.
- Capturas del analizador lógico de al menos dos tramas consecutivas y el
  ancho del pulso en RD10.
- Captura del osciloscopio del paso 3.
- Valores de `Errores` y `Atrasos` al terminar el paso 4.

### Reporte de cada prueba

Con `-registro archivo.csv`, `prueba_enlace` guarda una línea por trama
(tiempos, bytes enviados y recibidos, resultado). `herramientas/reporte`
genera a partir de ese archivo un reporte en PDF con tablas y gráficas
(duración de las transferencias, errores acumulados y mapa de bits
erróneos). Requiere Python 3, gnuplot y LaTeX (`latexmk`, `pdflatex`).

```
prueba_enlace -periodo 1000 -registro dspic_1khz.csv
python3 herramientas/reporte/reporte.py dspic_1khz.csv
```

Si junto al CSV existe `dspic_1khz_notas.tex`, se incluye en el reporte como
sección de análisis. `-reloj Hz` cambia la frecuencia de SCK (1 MHz por
omisión).

### Visor en tiempo real

`herramientas/visor_enlace` corre la misma prueba que `prueba_enlace` y, en
cada paso, un modelo equivalente al de Simulink con `daqPic`, de modo que
los experimentos con el motor pueden hacerse en Linux sin MATLAB:

- **Lazo abierto:** fuente → saturación → `daqPic`. La fuente es un
  generador de escalón, rampa, senoidal o cuadrada, en volts.
- **Lazo cerrado:** referencia → Σ → PID → saturación → `daqPic`, con la
  posición del encoder como retroalimentación. El PID es el *Discrete PID
  Controller* de Simulink en forma paralela (integrador de Euler hacia
  adelante, derivada con filtro N y anti-windup por sujeción). Como en
  `daqPic`, el paso k usa la posición que llegó en la transferencia k-1.

La ventana tiene una barra de herramientas (Iniciar/Detener con Ctrl+T,
modelo, periodo de muestreo `Ts`, tiempo final o número de tramas, salida),
el diagrama de bloques y el Scope. Un clic sobre un bloque muestra sus
parámetros a la izquierda; las ganancias, la referencia y la saturación se
cambian con la prueba en curso. La posición es relativa al inicio de la
prueba y se expresa en cuentas, vueltas, grados o radianes (bloque `daqPic`,
con las cuentas por vuelta del encoder). El Scope grafica el voltaje `u`, la
posición `y` con la referencia `r`, el error y la duración de cada
transferencia con el eje de tiempo ligado, con cursores, disparo por error y
estadísticas de la ventana; desde el bloque Scope se exportan `t`, `u`, `y`,
`r`, `e` y `dt` a `.mat` (MAT 4, `load` en MATLAB) o `.csv`, como *To
Workspace*. Se conservan los contadores `Errores` y `Atrasos`, la tabla de
tramas con error (con la respuesta esperada y el status de la respuesta
siguiente) y el mapa de bits erróneos.

Para comparar con Simulink, `SIMULINK/DaqPic/crear_modelo_pid.m` construye
el mismo lazo cerrado con `daqPic` y el *Discrete PID Controller*, con los
mismos valores por omisión que el visor, y guarda `t`, `u`, `y`, `r`, `e`,
`errores`, `atrasos` y `escala` en MAT 4. El bloque Scope del visor (o
`-comparar archivo.mat`) superpone ese archivo, o uno exportado por el
propio visor, a la corrida en curso e indica la diferencia RMS de `y`:

```
>> crear_modelo_pid('correr', true, 'archivo', 'pid_simulink.mat')   % en MATLAB
visor_enlace -periodo 1000 -tf 10 -cerrado -kp 0.003 -salida -comparar pid_simulink.mat
```

La salida arranca deshabilitada (reposo) salvo con `-salida`; al habilitarla,
el generador y el PID arrancan desde t = 0. Requiere GLFW y OpenGL (Fedora:
`glfw-devel mesa-libGL-devel`) además de libftdi1.

```
make -C herramientas/visor_enlace
herramientas/visor_enlace/visor_enlace -periodo 1000
herramientas/visor_enlace/visor_enlace -simulado     # sin hardware
herramientas/visor_enlace/visor_enlace -periodo 1000 -tf 10 -cerrado -kp 0.003
make -C herramientas/visor_enlace prueba             # pruebas sin hardware
```

Las pruebas sin hardware cubren `bits.h`, el generador, el PID, la
exportación y la lectura de .mat y .csv, y el lazo cerrado completo contra el simulador del dsPIC y de un
motor de primer orden.

### Batería de pruebas

`herramientas/bateria_pruebas.sh` corre en secuencia el lazo interno y el
dsPIC, cada uno lo más rápido posible y a 1 kHz, guarda registro y salida de
cada prueba y genera los reportes. Con `-visor` usa el visor y agrega al
reporte la captura de la ventana al terminar.

```
herramientas/bateria_pruebas.sh -visor
```
