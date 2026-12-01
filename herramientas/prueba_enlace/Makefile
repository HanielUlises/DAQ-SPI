# Compila prueba_enlace en Linux con libftdi1 (Fedora: libftdi-devel,
# Debian/Ubuntu: libftdi1-dev). En Windows se usa compilar.bat.

CXX      ?= g++
CXXFLAGS ?= -std=c++11 -O2 -Wall -Wextra
FTDI_CFLAGS ?= $(shell pkg-config --cflags libftdi1)
FTDI_LIBS   ?= $(shell pkg-config --libs libftdi1)

DEPS = prueba_enlace.cpp ../comun/enlace_prueba.h ../comun/mpsse_linux.h \
       ../../protocolo/daq_protocolo.h ../../protocolo/daq_canal.h

.PHONY: todo clean
todo: prueba_enlace prueba_enlace_fase2

# Fase 1: trama de 8 bytes, firmware MPLAB/dsPicDaq.hex
prueba_enlace: $(DEPS)
	$(CXX) $(CXXFLAGS) $(FTDI_CFLAGS) -o $@ prueba_enlace.cpp $(FTDI_LIBS)

# Fase 2: trama de 16 bytes con el ADS8343, firmware MPLAB/dsPicDaqFase2.hex
prueba_enlace_fase2: $(DEPS)
	$(CXX) $(CXXFLAGS) $(FTDI_CFLAGS) -DDAQ_FASE2 -o $@ prueba_enlace.cpp $(FTDI_LIBS)

clean:
	rm -f prueba_enlace prueba_enlace_fase2
