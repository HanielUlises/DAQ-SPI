CC      ?= gcc
CFLAGS  ?= -std=c99 -Wall -Wextra -Werror -O2

.PHONY: prueba prueba-fase2 clean

prueba: prueba_protocolo
	./prueba_protocolo

# La misma batería con la trama de 16 bytes de la fase 2 (ADS8343)
prueba-fase2: prueba_protocolo_fase2
	./prueba_protocolo_fase2

prueba_protocolo: prueba_protocolo.c daq_protocolo.h daq_canal.h
	$(CC) $(CFLAGS) -o $@ prueba_protocolo.c

prueba_protocolo_fase2: prueba_protocolo.c daq_protocolo.h daq_canal.h
	$(CC) $(CFLAGS) -DDAQ_FASE2 -o $@ prueba_protocolo.c

clean:
	rm -f prueba_protocolo prueba_protocolo.exe prueba_protocolo_fase2
