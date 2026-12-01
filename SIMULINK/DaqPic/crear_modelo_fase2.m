% Crea el modelo de prueba de la fase 2, fase2/DaqPicFase2Prueba.slx: la
% versión en tres bloques (daqPicInicio, daqPicEscribir, daqPicLeer) más
% daqPicAdc, compilados con compilar('fase2'). Requiere en el dsPIC el
% firmware MPLAB/dsPicDaqFase2.hex.
%
% Una senoidal de 1 V y 0.5 Hz va al DAC durante 10 s. Con VOUTA (terminal 1
% del DAC8554) unida a CH1 (terminal 3 del ADS8343), CH1 debe seguir a la
% curva "VOUTA esperado", 0.66 (u + 2.5): de 0.99 a 2.31 V. Las entradas en
% GND marcan 0 V. Los contadores de errores de comunicación y de pasos
% atrasados deben permanecer en 0. Los cuatro canales quedan en la variable
% adc del workspace (estructura con tiempo).
%
% DESCONECTAR EL MOTOR Y LA ETAPA DE POTENCIA: la salida se habilita.
%
% VREF y COM del bloque daqPicAdc son los mV medidos en el nodo del divisor
% (terminales 8 y 6 del ADS8343); se ajustan en el diálogo del bloque.

carpeta = fileparts(mfilename('fullpath'));
destino = fullfile(carpeta, 'fase2');

% Los bloques de la fase 2 llevan el mismo nombre que los de la fase 1: se
% trabaja en la carpeta fase2 para que sus .mexw64 tengan precedencia.
bloques = {'daqPicInicio', 'daqPicEscribir', 'daqPicLeer', 'daqPicAdc'};
if ~exist(destino, 'dir') || ...
        any(cellfun(@(b) ~exist(fullfile(destino, [b '.' mexext]), 'file'), bloques))
    compilar('fase2');
end
cd(destino);
fprintf('Carpeta actual: %s (bloques de la fase 2)\n', destino);

modelo = 'DaqPicFase2Prueba';
if bdIsLoaded(modelo)
    close_system(modelo, 0);
end
new_system(modelo);
set_param(modelo, 'SolverType', 'Fixed-step', 'Solver', 'FixedStepDiscrete', ...
    'FixedStep', '0.001', 'StopTime', '10');

% Parámetros: periodo de muestreo [s], sincronizar con tiempo real (0/1)
add_block('simulink/User-Defined Functions/S-Function', [modelo '/daqPicInicio'], ...
    'Parameters', '0.001, 1', 'FunctionName', 'daqPicInicio', ...
    'Position', [40 200 140 240]);

add_block('simulink/Sources/Sine Wave', [modelo '/Voltaje'], ...
    'Amplitude', '1', 'Frequency', '2*pi*0.5', 'SampleTime', '0.001', ...
    'Position', [40 85 90 115]);

add_block('simulink/User-Defined Functions/S-Function', [modelo '/daqPicEscribir'], ...
    'FunctionName', 'daqPicEscribir', 'Position', [240 80 340 130]);
add_block('simulink/User-Defined Functions/S-Function', [modelo '/daqPicLeer'], ...
    'FunctionName', 'daqPicLeer', 'Position', [240 195 340 245]);
% Parámetros: VREF [mV], COM [mV]
add_block('simulink/User-Defined Functions/S-Function', [modelo '/daqPicAdc'], ...
    'Parameters', '1650, 1650', 'FunctionName', 'daqPicAdc', ...
    'Position', [240 300 340 340]);

% VOUTA esperado = 3.3 (u + 2.5) / 5, para compararlo con CH1
add_block('simulink/Math Operations/Bias', [modelo '/+2.5'], ...
    'Bias', '2.5', 'Position', [160 20 190 40]);
add_block('simulink/Math Operations/Gain', [modelo '/VOUTA esperado'], ...
    'Gain', '3.3/5', 'Position', [240 15 290 45]);
add_block('simulink/Signal Routing/Demux', [modelo '/Canales'], ...
    'Outputs', '4', 'Position', [400 295 405 345]);
add_block('simulink/Signal Routing/Mux', [modelo '/VOUTA y canales'], ...
    'Inputs', '5', 'Position', [520 260 525 360]);

add_block('simulink/Sinks/Scope', [modelo '/Voltaje y posicion'], ...
    'NumInputPorts', '2', 'Position', [600 70 640 130]);
add_block('simulink/Sinks/Scope', [modelo '/ADS8343 [V]'], ...
    'Position', [600 290 640 330]);
add_block('simulink/Sinks/To Workspace', [modelo '/adc'], ...
    'VariableName', 'adc', 'SaveFormat', 'Structure With Time', ...
    'Position', [600 360 660 380]);
add_block('simulink/Sinks/Display', [modelo '/Errores'], ...
    'Position', [460 190 540 210]);
add_block('simulink/Sinks/Display', [modelo '/Atrasos'], ...
    'Position', [460 225 540 245]);

add_line(modelo, 'daqPicInicio/1', 'daqPicEscribir/1', 'autorouting', 'on');
add_line(modelo, 'daqPicInicio/1', 'daqPicLeer/1', 'autorouting', 'on');
add_line(modelo, 'daqPicInicio/1', 'daqPicAdc/1', 'autorouting', 'on');
add_line(modelo, 'Voltaje/1', 'daqPicEscribir/2', 'autorouting', 'on');
add_line(modelo, 'Voltaje/1', 'Voltaje y posicion/1', 'autorouting', 'on');
add_line(modelo, 'Voltaje/1', '+2.5/1', 'autorouting', 'on');
add_line(modelo, '+2.5/1', 'VOUTA esperado/1', 'autorouting', 'on');
add_line(modelo, 'daqPicLeer/1', 'Voltaje y posicion/2', 'autorouting', 'on');
add_line(modelo, 'daqPicLeer/2', 'Errores/1', 'autorouting', 'on');
add_line(modelo, 'daqPicLeer/3', 'Atrasos/1', 'autorouting', 'on');
add_line(modelo, 'daqPicAdc/1', 'Canales/1', 'autorouting', 'on');
add_line(modelo, 'daqPicAdc/1', 'adc/1', 'autorouting', 'on');
add_line(modelo, 'VOUTA esperado/1', 'VOUTA y canales/1', 'autorouting', 'on');
for c = 1:4
    add_line(modelo, sprintf('Canales/%d', c), sprintf('VOUTA y canales/%d', c + 1), ...
        'autorouting', 'on');
end
add_line(modelo, 'VOUTA y canales/1', 'ADS8343 [V]/1', 'autorouting', 'on');

save_system(modelo, fullfile(destino, [modelo '.slx']));
open_system(modelo);
fprintf('Listo: %s\n', fullfile(destino, [modelo '.slx']));
