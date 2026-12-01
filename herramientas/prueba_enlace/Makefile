# Compila prueba_enlace en Linux con libftdi1 (Fedora: libftdi-devel,
# Debian/Ubuntu: libftdi1-dev). En Windows se usa compilar.bat.
#
#   make windows-fase2   prueba_enlace_fase2.exe para Windows desde Linux,
#                        con MinGW-w64 (Fedora: mingw64-gcc-c++), enlazado
#                        en estático salvo libmpsse.dll. compilar.bat genera
#                        el mismo programa con Visual Studio.

CXX      ?= g++
CXXFLAGS ?= -std=c++11 -O2 -Wall -Wextra
FTDI_CFLAGS ?= $(shell pkg-config --cflags libftdi1)
FTDI_LIBS   ?= $(shell pkg-config --libs libftdi1)

DEPS = prueba_enlace.cpp ../comun/enlace_prueba.h ../comun/mpsse_linux.h \
       ../../protocolo/daq_protocolo.h ../../protocolo/daq_canal.h

.PHONY: todo windows-fase2 clean
todo: prueba_enlace prueba_enlace_fase2

# Fase 1: trama de 8 bytes, firmware MPLAB/dsPicDaq.hex
prueba_enlace: $(DEPS)
	$(CXX) $(CXXFLAGS) $(FTDI_CFLAGS) -o $@ prueba_enlace.cpp $(FTDI_LIBS)

# Fase 2: trama de 16 bytes con el ADS8343, firmware MPLAB/dsPicDaqFase2.hex
prueba_enlace_fase2: $(DEPS)
	$(CXX) $(CXXFLAGS) $(FTDI_CFLAGS) -DDAQ_FASE2 -o $@ prueba_enlace.cpp $(FTDI_LIBS)

MINGW_CXX ?= x86_64-w64-mingw32-g++
windows-fase2: prueba_enlace_fase2.exe
prueba_enlace_fase2.exe: $(DEPS)
	$(MINGW_CXX) -std=c++17 -O2 -Wall -Wextra -DDAQ_FASE2 -I../../SIMULINK/MergedPic \
	    -o $@ prueba_enlace.cpp ../../SIMULINK/MergedPic/libmpsse.dll \
	    -static -static-libgcc -static-libstdc++

clean:
	rm -f prueba_enlace prueba_enlace_fase2
