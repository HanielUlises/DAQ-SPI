# Compila panel_fase2, la ventana de prueba de la fase 2 (DAC8554 + ADS8343).
# Requiere lo mismo que visor_enlace: libftdi1 y GLFW 3 con OpenGL (Fedora:
# libftdi-devel glfw-devel mesa-libGL-devel). Dear ImGui e ImPlot se toman de
# ../visor_enlace/terceros.
#
#   make                      compila panel_fase2
#   ./panel_fase2             con el dsPIC (firmware MPLAB/dsPicDaqFase2.hex)
#   ./panel_fase2 -simulado   sin hardware

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
FTDI_CFLAGS ?= $(shell pkg-config --cflags libftdi1)
FTDI_LIBS   ?= $(shell pkg-config --libs libftdi1)
GLFW_CFLAGS ?= $(shell pkg-config --cflags glfw3)
GLFW_LIBS   ?= $(shell pkg-config --libs glfw3) -lGL

IMGUI  = ../visor_enlace/terceros/imgui
IMPLOT = ../visor_enlace/terceros/implot
INCLUDES = -I$(IMGUI) -I$(IMPLOT)

TERCEROS = $(IMGUI)/imgui.cpp $(IMGUI)/imgui_draw.cpp $(IMGUI)/imgui_tables.cpp \
           $(IMGUI)/imgui_widgets.cpp $(IMGUI)/backends/imgui_impl_glfw.cpp \
           $(IMGUI)/backends/imgui_impl_opengl3.cpp $(IMPLOT)/implot.cpp $(IMPLOT)/implot_items.cpp
OBJ_TERCEROS = $(patsubst %.cpp,obj/%.o,$(notdir $(TERCEROS)))

ENCABEZADOS = ../comun/enlace_prueba.h ../comun/mpsse_linux.h ../visor_enlace/simulador.h \
              ../../protocolo/daq_protocolo.h ../../protocolo/daq_canal.h

vpath %.cpp $(IMGUI) $(IMGUI)/backends $(IMPLOT)

panel_fase2: obj/panel_fase2.o $(OBJ_TERCEROS)
	$(CXX) -o $@ $^ $(FTDI_LIBS) $(GLFW_LIBS) -lpthread

obj/panel_fase2.o: panel_fase2.cpp $(ENCABEZADOS) | obj
	$(CXX) $(CXXFLAGS) -DDAQ_FASE2 $(INCLUDES) $(FTDI_CFLAGS) $(GLFW_CFLAGS) -c -o $@ $<

# Código de terceros: sin advertencias adicionales
obj/%.o: %.cpp | obj
	$(CXX) -std=c++17 -O2 $(INCLUDES) $(GLFW_CFLAGS) -c -o $@ $<

obj:
	mkdir -p obj

.PHONY: clean
clean:
	rm -rf obj panel_fase2
