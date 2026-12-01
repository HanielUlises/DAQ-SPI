# Compila visor_enlace en Linux. Requiere libftdi1 y GLFW 3 con OpenGL
# (Fedora: libftdi-devel glfw-devel mesa-libGL-devel; Debian/Ubuntu:
# libftdi1-dev libglfw3-dev libgl-dev). Dear ImGui e ImPlot están en
# terceros/ y se compilan aquí.
#
#   make            compila visor_enlace (fase 1, trama de 8 bytes)
#   make fase2      compila visor_enlace_fase2: trama de 16 bytes con el
#                   ADS8343, para el firmware MPLAB/dsPicDaqFase2.hex
#   make prueba     compila y ejecuta las pruebas de bits.h y del modelo
#                   (PID, exportación, lazo cerrado con el simulador; sin hardware)

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
FTDI_CFLAGS ?= $(shell pkg-config --cflags libftdi1)
FTDI_LIBS   ?= $(shell pkg-config --libs libftdi1)
GLFW_CFLAGS ?= $(shell pkg-config --cflags glfw3)
GLFW_LIBS   ?= $(shell pkg-config --libs glfw3) -lGL

IMGUI  = terceros/imgui
IMPLOT = terceros/implot
INCLUDES = -I$(IMGUI) -I$(IMPLOT)

TERCEROS = $(IMGUI)/imgui.cpp $(IMGUI)/imgui_draw.cpp $(IMGUI)/imgui_tables.cpp \
           $(IMGUI)/imgui_widgets.cpp $(IMGUI)/backends/imgui_impl_glfw.cpp \
           $(IMGUI)/backends/imgui_impl_opengl3.cpp $(IMPLOT)/implot.cpp $(IMPLOT)/implot_items.cpp
OBJ_TERCEROS = $(patsubst %.cpp,obj/%.o,$(notdir $(TERCEROS)))

ENCABEZADOS = adquisicion.h bits.h control.h diagrama.h exportar.h simulador.h \
              ../comun/enlace_prueba.h ../comun/mpsse_linux.h ../../protocolo/daq_protocolo.h \
              ../../protocolo/daq_canal.h

vpath %.cpp $(IMGUI) $(IMGUI)/backends $(IMPLOT)

visor_enlace: obj/visor_enlace.o obj/adquisicion.o obj/diagrama.o $(OBJ_TERCEROS)
	$(CXX) -o $@ $^ $(FTDI_LIBS) $(GLFW_LIBS) -lpthread

obj/visor_enlace.o: visor_enlace.cpp $(ENCABEZADOS) | obj
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(FTDI_CFLAGS) $(GLFW_CFLAGS) -c -o $@ $<

obj/adquisicion.o: adquisicion.cpp $(ENCABEZADOS) | obj
	$(CXX) $(CXXFLAGS) $(FTDI_CFLAGS) -c -o $@ $<

obj/diagrama.o: diagrama.cpp diagrama.h control.h | obj
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c -o $@ $<

# Código de terceros: sin advertencias adicionales
obj/%.o: %.cpp | obj
	$(CXX) -std=c++17 -O2 $(INCLUDES) $(GLFW_CFLAGS) -c -o $@ $<

obj:
	mkdir -p obj

# Fase 2: los objetos que dependen de la trama se compilan aparte con
# -DDAQ_FASE2; diagrama.o y los de terceros son los mismos.
.PHONY: fase2
fase2: visor_enlace_fase2

visor_enlace_fase2: obj/fase2/visor_enlace.o obj/fase2/adquisicion.o obj/diagrama.o $(OBJ_TERCEROS)
	$(CXX) -o $@ $^ $(FTDI_LIBS) $(GLFW_LIBS) -lpthread

obj/fase2/visor_enlace.o: visor_enlace.cpp $(ENCABEZADOS) | obj/fase2
	$(CXX) $(CXXFLAGS) -DDAQ_FASE2 $(INCLUDES) $(FTDI_CFLAGS) $(GLFW_CFLAGS) -c -o $@ $<

obj/fase2/adquisicion.o: adquisicion.cpp $(ENCABEZADOS) | obj/fase2
	$(CXX) $(CXXFLAGS) -DDAQ_FASE2 $(FTDI_CFLAGS) -c -o $@ $<

obj/fase2:
	mkdir -p obj/fase2

prueba_bits: prueba_bits.cpp bits.h simulador.h ../comun/enlace_prueba.h
	$(CXX) -std=c++11 -O2 -Wall -Wextra $(FTDI_CFLAGS) -o $@ prueba_bits.cpp $(FTDI_LIBS)

prueba_control: prueba_control.cpp adquisicion.cpp $(ENCABEZADOS)
	$(CXX) $(CXXFLAGS) $(FTDI_CFLAGS) -o $@ prueba_control.cpp adquisicion.cpp $(FTDI_LIBS) -lpthread

.PHONY: prueba clean
prueba: prueba_bits prueba_control
	./prueba_bits
	./prueba_control

clean:
	rm -rf obj visor_enlace visor_enlace_fase2 prueba_bits prueba_control
