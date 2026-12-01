function compilar(fase)
% Compila las S-Functions de la DAQ: daqPic (un solo bloque), la versión en
% tres bloques, daqPicInicio, daqPicEscribir y daqPicLeer, y los mismos tres
% bloques con los nombres y puertos de los anteriores: initializePic,
% escribirPic y leerPic.
%
%   compilar            fase 1 (firmware dsPicDaq, trama de 8 bytes), en
%                       esta carpeta
%   compilar('fase2')   fase 2 (firmware dsPicDaqFase2, trama de 16 bytes con
%                       el ADS8343), en la subcarpeta fase2: daqPicInicio,
%                       daqPicEscribir, daqPicLeer, initializePic,
%                       escribirPic, leerPic y daqPicAdc, que entrega los
%                       cuatro canales del ADC. daqPic no se compila en la
%                       fase 2: no tiene salida para el ADC.
%
% Los bloques de las dos fases tienen el mismo nombre y no se entienden con
% el mismo firmware: para la fase 2 el modelo debe ejecutarse con la carpeta
% fase2 como carpeta actual (crear_modelo_fase2 la usa así), de modo que sus
% .mexw64 tengan precedencia sobre los de esta carpeta.
%
% Requiere un compilador de C++ configurado para MEX (mex -setup C++). Si un
% modelo está abierto y ya se simuló, ejecutar antes "clear mex" para liberar
% los archivos .mexw64.

if nargin < 1
    fase = 'fase1';
end

carpeta = fileparts(mfilename('fullpath'));
anterior = cd(carpeta);
regresar = onCleanup(@() cd(anterior));

switch fase
    case 'fase1'
        mex('daqPic.cpp', 'libmpsse.lib');
        mex('daqPicInicio.cpp', 'libmpsse.lib');
        mex('daqPicEscribir.cpp');
        mex('daqPicLeer.cpp');
        mex('initializePic.cpp', 'libmpsse.lib');
        mex('escribirPic.cpp');
        mex('leerPic.cpp');
        fprintf(['Listo: daqPic, daqPicInicio, daqPicEscribir, daqPicLeer, initializePic, ' ...
                 'escribirPic y leerPic en %s\n'], carpeta);

    case 'fase2'
        destino = fullfile(carpeta, 'fase2');
        if ~exist(destino, 'dir')
            mkdir(destino);
        end
        opciones = {'-DDAQ_FASE2', '-outdir', destino};
        mex(opciones{:}, 'daqPicInicio.cpp', 'libmpsse.lib');
        mex(opciones{:}, 'daqPicEscribir.cpp');
        mex(opciones{:}, 'daqPicLeer.cpp');
        mex(opciones{:}, 'initializePic.cpp', 'libmpsse.lib');
        mex(opciones{:}, 'escribirPic.cpp');
        mex(opciones{:}, 'leerPic.cpp');
        mex(opciones{:}, 'daqPicAdc.cpp');
        % Las DLL deben estar junto a los .mexw64 que las cargan
        copyfile('libmpsse.dll', destino);
        copyfile('msvcr120.dll', destino);
        fprintf(['Listo (fase 2): daqPicInicio, daqPicEscribir, daqPicLeer, initializePic, ' ...
                 'escribirPic, leerPic y daqPicAdc en %s\n'], destino);

    otherwise
        error('compilar: fase desconocida "%s"; use compilar o compilar(''fase2'').', fase);
end
end
