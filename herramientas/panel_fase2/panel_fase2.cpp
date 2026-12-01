/*
 * panel_fase2: ventana sencilla para probar la fase 2 del DAQ-SPI (DAC8554 +
 * ADS8343 en el enlace con la PC). No tiene modelo ni PID: sólo lo necesario
 * para los pasos de PRUEBAS.md, sección 5.
 *
 *   - Las cuatro entradas del ADS8343 en grande (mV, barra, código, mínimo y
 *     máximo) y graficadas contra el tiempo.
 *   - La salida del DAC: fija (con botones para -2, 0 y 1 V), rampa o
 *     senoidal, con el VOUTA que debería medirse. VOUTA esperado se grafica
 *     junto a los canales para el paso 5 (VOUTA unida a CH1).
 *   - El encoder y el estado del enlace (tramas, errores, duración).
 *   - Comprobaciones automáticas: enlace sin errores, ADC convirtiendo y
 *     CH1 igual a VOUTA.
 *
 * Usa el mismo núcleo que prueba_enlace (herramientas/comun/enlace_prueba.h)
 * en un hilo aparte, y el simulador del visor para correr sin hardware.
 * Requiere el firmware MPLAB/dsPicDaqFase2.hex (trama de 16 bytes).
 *
 * Uso: panel_fase2 [-simulado] [-periodo us] [-reloj Hz] [-vref mV] [-com mV]
 *                  [-iniciar] [-salida] [-captura archivo.ppm]
 * -iniciar arranca al abrir; -salida habilita la salida desde el inicio;
 * -captura guarda la ventana a los 5 s, imprime un resumen y sale.
 */
#ifndef DAQ_FASE2
#error "panel_fase2 se compila con -DDAQ_FASE2 (ver el Makefile)"
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <GLFW/glfw3.h>

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "implot.h"

#include "../comun/enlace_prueba.h"
#include "../visor_enlace/simulador.h"

static const ImVec4 kColorCanal[DAQ_ADC_CANALES] = {
    ImVec4(1.0f, 1.0f, 0.0f, 1.0f), ImVec4(0.0f, 1.0f, 1.0f, 1.0f),
    ImVec4(1.0f, 0.3f, 1.0f, 1.0f), ImVec4(0.3f, 1.0f, 0.3f, 1.0f),
};
static const ImVec4 kVerde(0.3f, 0.9f, 0.3f, 1.0f);
static const ImVec4 kRojo(1.0f, 0.3f, 0.3f, 1.0f);
static const ImVec4 kNaranja(1.0f, 0.6f, 0.1f, 1.0f);
static const ImVec4 kGris(0.6f, 0.6f, 0.6f, 1.0f);
static const ImVec4 kBlanco(0.95f, 0.95f, 0.95f, 1.0f);

/* VOUTA para un código del DAC, con VREFH en VTG (3.3 V) */
static double vouta_mv(uint16_t dac)
{
    return 3300.0 * dac / 65536.0;
}

/* ---- Hilo del enlace ---------------------------------------------------- */

enum Forma { FORMA_FIJA, FORMA_RAMPA, FORMA_SENO };

/* Lo que el hilo publica por cada trama */
struct Punto {
    double t;                           /* s */
    float dt;                           /* duración de la transferencia, us */
    float vouta;                        /* VOUTA esperado, mV */
    bool salida;
    bool valido;                        /* adc y posición vienen de una respuesta válida */
    int16_t adc[DAQ_ADC_CANALES];
    int32_t posicion;
};

class Enlace {
public:
    /* Controles que la interfaz cambia en cualquier momento */
    std::atomic<bool> salida{false};
    std::atomic<int> forma{FORMA_FIJA};
    std::atomic<double> voltaje{0.0};       /* valor fijo, o centro de la rampa y la senoidal */
    std::atomic<double> amplitud{1.0};
    std::atomic<double> frecuencia{0.5};
    std::atomic<bool> reset_encoder{false};

    ~Enlace() { detener(); }

    bool iniciar(bool simulado, double periodo_us, unsigned long reloj, std::string &error,
                 std::string &aviso)
    {
        detener();
        simulado_ = simulado;
        periodo_us_ = periodo_us;
        reloj_ = reloj;
        aviso.clear();
        if (simulado_) {
            sim_ = Simulador();
        } else {
            char buf[160];
            DaqCanal canal;
            if (!enlace_abrir((DWORD)reloj_, false, &h_, buf, sizeof buf, &canal)) {
                error = buf;
                return false;
            }
            if (!canal.responde) {
                aviso = "El dsPIC no respondió por ninguna interfaz del FT2232H. ¿Tiene "
                        "MPLAB/dsPicDaqFase2.hex? (" + std::string(canal.detalle) + ")";
            }
        }
        {
            std::lock_guard<std::mutex> l(mutex_);
            pendientes_.clear();
            prueba_iniciar(&estado_);
            atrasos_ = 0;
        }
        detener_ = false;
        corriendo_ = true;
        hilo_ = std::thread(&Enlace::ciclo, this);
        return true;
    }

    void detener()
    {
        detener_ = true;
        if (hilo_.joinable()) hilo_.join();
    }

    bool activo()
    {
        if (!corriendo_ && hilo_.joinable()) hilo_.join();
        return corriendo_;
    }

    /* Mueve los puntos nuevos a destino y copia el estado de la prueba */
    void extraer(std::deque<Punto> &destino, EstadoPrueba &estado, unsigned long &atrasos)
    {
        std::lock_guard<std::mutex> l(mutex_);
        destino.insert(destino.end(), pendientes_.begin(), pendientes_.end());
        pendientes_.clear();
        estado = estado_;
        atrasos = atrasos_;
    }

private:
    std::thread hilo_;
    std::atomic<bool> detener_{false};
    std::atomic<bool> corriendo_{false};
    bool simulado_ = false;
    double periodo_us_ = 1000.0;
    unsigned long reloj_ = 1000000;
    FT_HANDLE h_ = NULL;
    Simulador sim_;

    std::mutex mutex_;
    std::vector<Punto> pendientes_;
    EstadoPrueba estado_;
    unsigned long atrasos_ = 0;

    double senal(double t) const
    {
        const double v0 = voltaje, a = amplitud, f = frecuencia;
        double v = v0;
        if (forma == FORMA_RAMPA) {
            const double fase = t * f - std::floor(t * f);
            v = v0 + a * (fase < 0.5 ? -1.0 + 4.0 * fase : 3.0 - 4.0 * fase);
        } else if (forma == FORMA_SENO) {
            v = v0 + a * std::sin(2.0 * M_PI * f * t);
        }
        return std::max(-DAQ_V_MAX, std::min(DAQ_V_MAX, v));
    }

    void ciclo()
    {
        EstadoPrueba e;
        prueba_iniciar(&e);
        unsigned long atrasos = 0;
        int16_t adc[DAQ_ADC_CANALES] = {0, 0, 0, 0};
        int32_t posicion = 0;
        bool valido = false;
        bool salida_anterior = false;
        double t_habilitada = 0.0;

        const double inicio = reloj_us();
        double siguiente = inicio;
        unsigned long k = 0;
        for (; !detener_; k++) {
            const double ts = periodo_us_ > 0.0 ? k * periodo_us_ * 1e-6 : (reloj_us() - inicio) * 1e-6;
            const bool sal = salida;
            if (sal && !salida_anterior) t_habilitada = ts;
            salida_anterior = sal;

            /* Con la salida deshabilitada el campo del DAC varía al azar, como
             * en prueba_enlace, y el dsPIC lo ignora */
            const uint16_t dac = sal ? daq_voltaje_a_dac(senal(ts - t_habilitada)) : aleatorio();
            uint8_t flags = sal ? DAQ_FLAG_SALIDA_HAB : 0u;
            if (reset_encoder.exchange(false)) flags |= DAQ_FLAG_RESET_ENC;

            Trama t;
            t.k = k;
            daq_armar_trama_pc(t.tx, (uint8_t)k, dac, flags);
            if (periodo_us_ > 0.0) {
                siguiente += periodo_us_;
                while (reloj_us() < siguiente) {
                }
            }
            const double t0 = reloj_us();
            t.t_us = t0 - inicio;
            DWORD n = 0;
            FT_STATUS st;
            if (simulado_) {
                sim_.transferir(t.tx, t.rx, t.t_us);
                const double fin = t0 + sim_.duracion_us((double)reloj_);
                while (reloj_us() < fin) {
                }
                st = FT_OK;
                n = DAQ_TRAMA_LEN;
            } else {
                st = SPI_ReadWrite(h_, t.rx, t.tx, DAQ_TRAMA_LEN, &n, kOpciones);
            }
            t.dt_us = reloj_us() - t0;
            prueba_procesar(&e, &t, st, n, false);
            if (periodo_us_ > 0.0 && t.dt_us > periodo_us_) atrasos++;

            /* La primera respuesta trae lo de antes de la prueba */
            if (t.status >= 0 && k > 0) {
                memcpy(adc, t.adc, sizeof adc);
                posicion = t.posicion;
                valido = true;
            }

            Punto p;
            p.t = ts;
            p.dt = (float)t.dt_us;
            p.vouta = (float)vouta_mv(sal ? dac : (uint16_t)DAQ_DAC_REPOSO);
            p.salida = sal;
            p.valido = valido;
            memcpy(p.adc, adc, sizeof adc);
            p.posicion = posicion;

            std::lock_guard<std::mutex> l(mutex_);
            if (pendientes_.size() < 500000u) pendientes_.push_back(p);
            estado_ = e;
            atrasos_ = atrasos;
        }
        if (!simulado_) {
            enlace_cerrar(h_, false, (uint8_t)k);
            h_ = NULL;
        }
        salida = false;     /* enlace_cerrar dejó la salida en reposo */
        corriendo_ = false;
    }
};

/* ---- Estado de la ventana ----------------------------------------------- */

struct Panel {
    Enlace enl;
    bool simulado = false;
    double periodo_ms = 1.0;
    unsigned long reloj = 1000000;
    double vref = DAQ_ADC_VREF_MV;
    double com = DAQ_ADC_COM_MV;
    bool iniciada = false;
    std::string error, aviso;

    std::deque<Punto> hist;             /* últimos kHistorial_s segundos */
    EstadoPrueba e;
    unsigned long atrasos = 0;
    double ventana_s = 10.0;
    bool ver[DAQ_ADC_CANALES] = {true, true, true, true};
    bool ver_vouta = true;
    int16_t mn[DAQ_ADC_CANALES], mx[DAQ_ADC_CANALES];
    bool hay_mm = false;
    int32_t origen = 0;                 /* para poner la posición en cero en la PC */
};

static const double kHistorial_s = 120.0;

static double mv(const Panel &p, int16_t codigo)
{
    return daq_adc_a_mv(codigo, p.vref, p.com);
}

static void iniciar(Panel &p)
{
    p.error.clear();
    if (!p.enl.iniciar(p.simulado, p.periodo_ms * 1e3, p.reloj, p.error, p.aviso)) return;
    p.iniciada = true;
    p.hist.clear();
    p.hay_mm = false;
    p.origen = 0;
}

static void actualizar(Panel &p)
{
    const size_t antes = p.hist.size();
    p.enl.extraer(p.hist, p.e, p.atrasos);
    for (size_t i = antes; i < p.hist.size(); i++) {
        const Punto &q = p.hist[i];
        if (!q.valido) continue;
        for (unsigned c = 0; c < DAQ_ADC_CANALES; c++) {
            if (!p.hay_mm || q.adc[c] < p.mn[c]) p.mn[c] = q.adc[c];
            if (!p.hay_mm || q.adc[c] > p.mx[c]) p.mx[c] = q.adc[c];
        }
        p.hay_mm = true;
    }
    if (!p.hist.empty()) {
        const double limite = p.hist.back().t - kHistorial_s;
        while (!p.hist.empty() && p.hist.front().t < limite) p.hist.pop_front();
    }
}

/* Media de |CH1 - VOUTA esperado| en el último medio segundo con la salida
 * habilitada; NAN si no hay datos */
static double diferencia_ch1(const Panel &p, double *ch1, double *esperado)
{
    if (p.hist.empty()) return NAN;
    const double desde = p.hist.back().t - 0.5;
    double suma = 0.0, s1 = 0.0, se = 0.0;
    size_t n = 0;
    for (size_t i = p.hist.size(); i-- > 0;) {
        const Punto &q = p.hist[i];
        if (q.t < desde) break;
        if (!q.valido || !q.salida) continue;
        const double a = mv(p, q.adc[1]);
        suma += std::fabs(a - q.vouta);
        s1 += a;
        se += q.vouta;
        n++;
    }
    if (n < 50) return NAN;
    *ch1 = s1 / n;
    *esperado = se / n;
    return suma / n;
}

/* ---- Utilidades de la interfaz ------------------------------------------ */

static void ayuda(const char *texto)
{
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(texto);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

static bool boton_color(const char *texto, ImVec4 color, ImVec2 tam = ImVec2(0, 0))
{
    ImGui::PushStyleColor(ImGuiCol_Button, color);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          ImVec4(std::min(1.0f, color.x * 1.2f + 0.05f), std::min(1.0f, color.y * 1.2f + 0.05f),
                                 std::min(1.0f, color.z * 1.2f + 0.05f), 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, color);
    const bool r = ImGui::Button(texto, tam);
    ImGui::PopStyleColor(3);
    return r;
}

/* Indicador de una comprobación: 1 bien, -1 mal, 0 pendiente */
static void comprobacion(int estado, const char *titulo, const char *detalle)
{
    const ImVec4 color = estado > 0 ? kVerde : estado < 0 ? kRojo : kGris;
    ImGui::TextColored(color, "%s", estado > 0 ? "[ OK ]" : estado < 0 ? "[ X  ]" : "[ .. ]");
    ImGui::SameLine();
    ImGui::TextUnformatted(titulo);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextDisabled("       %s", detalle);
    ImGui::PopTextWrapPos();
}

/* ---- Partes de la ventana ----------------------------------------------- */

static void barra(Panel &p)
{
    const float f = ImGui::GetFontSize();
    const bool activo = p.enl.activo();
    const ImVec2 tam(f * 7, ImGui::GetFrameHeight() * 1.25f);
    if (!activo) {
        if (boton_color("▶  Iniciar", ImVec4(0.12f, 0.45f, 0.18f, 1.0f), tam)) iniciar(p);
    } else {
        if (boton_color("■  Detener", ImVec4(0.55f, 0.12f, 0.12f, 1.0f), tam)) p.enl.detener();
    }
    ImGui::SetItemTooltip("Ctrl+T");

    ImGui::SameLine(0.0f, f * 1.2f);
    ImGui::AlignTextToFramePadding();
    ImGui::BeginDisabled(activo);
    int modo = p.simulado ? 1 : 0;
    static const char *const kModos[2] = {"dsPIC (FT2232H)", "simulado"};
    ImGui::SetNextItemWidth(f * 10);
    if (ImGui::Combo("##modo", &modo, kModos, 2)) p.simulado = modo == 1;
    ImGui::SameLine(0.0f, f * 1.2f);
    ImGui::TextUnformatted("Ts [ms]");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(f * 4);
    if (ImGui::InputDouble("##ts", &p.periodo_ms, 0.0, 0.0, "%.3g")) p.periodo_ms = std::max(0.0, p.periodo_ms);
    ImGui::SetItemTooltip("Periodo entre tramas. 1 ms es lo que usa Simulink; 0, lo más rápido posible.");
    ImGui::EndDisabled();

    ImGui::SameLine(0.0f, f * 1.5f);
    const unsigned long errores = prueba_errores(&p.e.c);
    if (!p.error.empty()) {
        ImGui::TextColored(kRojo, "%s", p.error.c_str());
    } else if (!p.iniciada) {
        ImGui::TextDisabled("Conecta la Curiosity Nano y el FT2232H y pulsa Iniciar.");
    } else {
        ImGui::TextColored(activo ? kVerde : kGris, activo ? "En ejecución" : "Detenido");
        ImGui::SameLine(0.0f, f);
        if (errores == 0) {
            ImGui::TextColored(kVerde, "SIN ERRORES");
        } else {
            ImGui::TextColored(kRojo, "%lu ERRORES", errores);
        }
        ImGui::SameLine(0.0f, f);
        const double t = p.hist.empty() ? 0.0 : p.hist.back().t;
        ImGui::TextDisabled("%lu tramas, t = %.1f s", p.e.c.tramas, t);
    }
    const char *etiqueta = "FASE 2 · DAC8554 + ADS8343";
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(etiqueta).x - f * 1.5f);
    ImGui::TextColored(kNaranja, "%s", etiqueta);
}

/* Tarjeta de un canal: valor grande, barra, código y extremos */
static void tarjeta(Panel &p, unsigned c, float ancho, float alto)
{
    const float f = ImGui::GetFontSize();
    char id[16];
    snprintf(id, sizeof id, "ch%u", c);
    ImGui::BeginChild(id, ImVec2(ancho, alto), ImGuiChildFlags_Borders);
    ImGui::TextColored(kColorCanal[c], "CH%u", c);
    ImGui::SameLine();
    ImGui::TextDisabled("terminal %u del ADS8343", c + 2);
    ImGui::SameLine(ancho - f * 6.5f);
    ImGui::PushID((int)c);
    ImGui::Checkbox("graficar", &p.ver[c]);
    ImGui::PopID();

    const bool hay = !p.hist.empty() && p.hist.back().valido;
    const double valor = hay ? mv(p, p.hist.back().adc[c]) : 0.0;
    ImGui::PushFont(NULL, f * 2.6f);
    if (hay) {
        ImGui::TextColored(kColorCanal[c], "%6.0f", valor);
    } else {
        ImGui::TextDisabled("    —");
    }
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + f * 1.3f);
    ImGui::TextUnformatted("mV");

    const double escala = 2.0 * p.vref;
    const double fr = hay && escala > 0.0 ? (valor - (p.com - p.vref)) / escala : 0.0;
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(kColorCanal[c].x * 0.7f, kColorCanal[c].y * 0.7f,
                                                         kColorCanal[c].z * 0.7f, 1.0f));
    ImGui::ProgressBar((float)std::max(0.0, std::min(1.0, fr)), ImVec2(-1, f * 0.7f), "");
    ImGui::PopStyleColor();
    if (hay) {
        ImGui::TextDisabled("código %d", p.hist.back().adc[c]);
    } else {
        ImGui::TextDisabled("sin lecturas");
    }
    if (p.hay_mm) {
        ImGui::TextDisabled("mín %.0f  máx %.0f mV", mv(p, p.mn[c]), mv(p, p.mx[c]));
    }
    ImGui::EndChild();
}

static void panel_salida(Panel &p)
{
    const float f = ImGui::GetFontSize();
    ImGui::SeparatorText("Salida (DAC8554, VOUTA)");
    const bool activo = p.enl.activo();
    const bool sal = p.enl.salida;
    ImGui::BeginDisabled(!activo);
    if (sal) {
        if (boton_color("SALIDA HABILITADA", ImVec4(0.75f, 0.1f, 0.1f, 1.0f), ImVec2(-1, 0))) p.enl.salida = false;
        ImGui::SetItemTooltip("Clic: deshabilitar (el DAC va al reposo)");
    } else {
        if (ImGui::Button("Habilitar salida", ImVec2(-1, 0))) p.enl.salida = true;
        ImGui::SetItemTooltip("El DAC sigue a la señal de abajo. Si el motor está conectado, se mueve.");
    }
    ImGui::EndDisabled();
    ImGui::TextColored(kNaranja, "Para el paso 5 desconecta el motor.");

    int forma = p.enl.forma;
    ImGui::RadioButton("fija", &forma, FORMA_FIJA);
    ImGui::SameLine();
    ImGui::RadioButton("rampa", &forma, FORMA_RAMPA);
    ImGui::SameLine();
    ImGui::RadioButton("senoidal", &forma, FORMA_SENO);
    p.enl.forma = forma;

    double v0 = p.enl.voltaje;
    ImGui::SetNextItemWidth(-f * 7);
    if (ImGui::SliderScalar(forma == FORMA_FIJA ? "voltaje [V]" : "centro [V]", ImGuiDataType_Double, &v0,
                            &(const double &)(-DAQ_V_MAX), &(const double &)(DAQ_V_MAX), "%.2f")) {
        p.enl.voltaje = v0;
    }
    if (forma == FORMA_FIJA) {
        static const double kRapidos[4] = {-2.0, 0.0, 1.0, 2.5};
        for (int i = 0; i < 4; i++) {
            char b[16];
            snprintf(b, sizeof b, "%+.0f V", kRapidos[i]);
            if (i > 0) ImGui::SameLine();
            if (ImGui::Button(b, ImVec2(f * 3.6f, 0))) p.enl.voltaje = kRapidos[i];
        }
    } else {
        double a = p.enl.amplitud, fr = p.enl.frecuencia;
        ImGui::SetNextItemWidth(-f * 7);
        if (ImGui::InputDouble("amplitud [V]", &a, 0.1, 0.5, "%.2f")) p.enl.amplitud = std::max(0.0, a);
        ImGui::SetNextItemWidth(-f * 7);
        if (ImGui::InputDouble("frecuencia [Hz]", &fr, 0.1, 1.0, "%.2f")) p.enl.frecuencia = std::max(0.01, fr);
    }
    const double v = p.enl.voltaje;
    if (forma == FORMA_FIJA) {
        ImGui::Text("VOUTA esperado: %.0f mV", vouta_mv(daq_voltaje_a_dac(v)));
    } else {
        ImGui::Text("VOUTA esperado: %.0f a %.0f mV", vouta_mv(daq_voltaje_a_dac(v - p.enl.amplitud)),
                    vouta_mv(daq_voltaje_a_dac(v + p.enl.amplitud)));
    }
    ayuda("VOUTA = 3.3 V · código / 65536 = 0.66 (V + 2.5), con VREFH (terminal 3) en 3.3 V. "
          "Con la salida deshabilitada el DAC queda en el reposo.");
}

static void panel_adc(Panel &p)
{
    const float f = ImGui::GetFontSize();
    ImGui::SeparatorText("Referencia del ADS8343");
    ImGui::SetNextItemWidth(f * 5);
    ImGui::InputDouble("VREF [mV]", &p.vref, 0.0, 0.0, "%.0f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(f * 5);
    ImGui::InputDouble("COM [mV]", &p.com, 0.0, 0.0, "%.0f");
    ayuda("Lo que marca el multímetro en el nodo del divisor (terminales 8 y 6). Sólo cambia la "
          "conversión a mV; se puede ajustar con la prueba en curso.");
    if (ImGui::Button("Reiniciar mín/máx")) p.hay_mm = false;
}

static void panel_encoder(Panel &p)
{
    ImGui::SeparatorText("Encoder");
    const bool hay = !p.hist.empty() && p.hist.back().valido;
    if (hay) {
        ImGui::Text("posición %ld cuentas", (long)(p.hist.back().posicion - p.origen));
    } else {
        ImGui::TextDisabled("posición —");
    }
    ImGui::BeginDisabled(!p.enl.activo());
    if (ImGui::Button("Poner en cero")) p.enl.reset_encoder = true;
    ImGui::EndDisabled();
    ayuda("Pone en cero el contador del QEI en el dsPIC.");
}

static void panel_enlace(Panel &p)
{
    ImGui::SeparatorText("Enlace");
    const Contadores &c = p.e.c;
    if (ImGui::BeginTable("cont", 2, ImGuiTableFlags_SizingStretchProp)) {
        auto fila = [](const char *n, unsigned long v, bool error) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(n);
            ImGui::TableNextColumn();
            if (error && v > 0) ImGui::TextColored(kRojo, "%lu", v); else ImGui::Text("%lu", v);
        };
        fila("tramas", c.tramas, false);
        fila("errores en la PC", c.err_usb + c.err_inicio + c.err_crc + c.err_seq, true);
        fila("errores del dsPIC", c.pic_crc + c.pic_inicio + c.pic_longitud + c.pic_vigilancia, true);
        fila("reinicios del dsPIC", prueba_reinicios(&c), true);
        fila("atrasos (dt > Ts)", p.atrasos, false);
        ImGui::EndTable();
    }
    if (c.tramas > 0) {
        ImGui::TextDisabled("dt: mín %.0f, media %.0f, máx %.0f us", p.e.t_min, p.e.t_suma / c.tramas, p.e.t_max);
    }
}

static void panel_comprobaciones(Panel &p)
{
    ImGui::SeparatorText("Comprobaciones");
    const Contadores &c = p.e.c;
    const unsigned long errores = prueba_errores(&c);
    char buf[200];

    /* 1. Enlace */
    int s1 = 0;
    if (errores > 0) {
        s1 = -1;
        snprintf(buf, sizeof buf, "%lu errores; ver PRUEBAS.md, sección 2.", errores);
    } else if (c.tramas >= 2000) {
        s1 = 1;
        snprintf(buf, sizeof buf, "%lu tramas sin errores.", c.tramas);
    } else {
        snprintf(buf, sizeof buf, "Faltan tramas (%lu de 2000).", c.tramas);
    }
    comprobacion(s1, "Enlace sin errores", buf);

    /* 2. El ADC convierte: los códigos no están pegados en 0 ni en -1 */
    int s2 = 0;
    const EstadoPrueba &e = p.e;
    if (e.adc_n > 200) {
        bool cero = true, menos_uno = true;
        for (unsigned k = 0; k < DAQ_ADC_CANALES; k++) {
            if (e.adc_min[k] != 0 || e.adc_max[k] != 0) cero = false;
            if (e.adc_min[k] != -1 || e.adc_max[k] != -1) menos_uno = false;
        }
        if (cero) {
            s2 = -1;
            snprintf(buf, sizeof buf, "Todos los códigos son 0 (DOUT en bajo): revisa CS (RB7 → 15), "
                                      "DIN (RB2 → 14), DCLK (RB0 → 16) y SHDN (7) a 3.3 V.");
        } else if (menos_uno) {
            s2 = -1;
            snprintf(buf, sizeof buf, "Todos los códigos son −1 (DOUT en alto): revisa DOUT (12 → RB1).");
        } else {
            s2 = 1;
            snprintf(buf, sizeof buf, "Llegan lecturas; mueve CH0 entre GND y 3.3 V para confirmar.");
        }
    } else if (c.tramas > 200 && e.adc_n == 0) {
        s2 = -1;
        snprintf(buf, sizeof buf, "Ninguna respuesta válida. ¿El dsPIC tiene dsPicDaqFase2.hex?");
    } else {
        snprintf(buf, sizeof buf, "Esperando lecturas.");
    }
    comprobacion(s2, "El ADS8343 convierte", buf);

    /* 3. CH1 = VOUTA */
    double ch1 = 0.0, esp = 0.0;
    const double d = diferencia_ch1(p, &ch1, &esp);
    int s3 = 0;
    if (std::isnan(d)) {
        snprintf(buf, sizeof buf, "Une VOUTA (DAC, terminal 1) con CH1 (ADC, terminal 3) y habilita "
                                  "la salida.");
    } else {
        s3 = d < 50.0 ? 1 : -1;
        snprintf(buf, sizeof buf, "CH1 %.0f mV, VOUTA esperado %.0f mV: diferencia media %.0f mV%s",
                 ch1, esp, d, d < 50.0 ? "." : " (más de 50 mV: ¿VOUTA unida a CH1? ¿VREF/COM medidos?)");
    }
    comprobacion(s3, "CH1 sigue a VOUTA (paso 5)", buf);
}

/* Gráfica de los cuatro canales y de VOUTA esperado */
static void grafica(Panel &p, float alto)
{
    const float f = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(f * 4);
    ImGui::InputDouble("ventana [s]", &p.ventana_s, 0.0, 0.0, "%.3g");
    p.ventana_s = std::max(0.1, std::min(kHistorial_s, p.ventana_s));
    ImGui::SameLine(0.0f, f);
    ImGui::Checkbox("VOUTA esperado", &p.ver_vouta);
    ayuda("Línea blanca: el VOUTA que corresponde a lo que se envía al DAC. En el paso 5, CH1 debe "
          "quedar encima de ella.");

    const double t_fin = p.hist.empty() ? p.ventana_s : std::max(p.hist.back().t, p.ventana_s);
    const double t_ini = t_fin - p.ventana_s;
    size_t i0 = 0;
    {
        size_t a = 0, b = p.hist.size();
        while (a < b) {
            const size_t m = (a + b) / 2;
            if (p.hist[m].t < t_ini) a = m + 1; else b = m;
        }
        i0 = a;
    }
    const size_t n = p.hist.size() - i0;
    const size_t paso = std::max<size_t>(1, n / 4000);
    static std::vector<double> xs, ys;

    if (ImPlot::BeginPlot("##adc", ImVec2(-1, alto - ImGui::GetFrameHeightWithSpacing()))) {
        ImPlot::SetupAxes("t [s]", "mV", 0, 0);
        ImPlot::SetupAxisLimits(ImAxis_X1, t_ini, t_fin, ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, -150.0, 3450.0, ImPlotCond_Once);
        ImPlot::SetupLegend(ImPlotLocation_NorthWest, ImPlotLegendFlags_Horizontal);
        for (int c = -1; c < (int)DAQ_ADC_CANALES; c++) {
            if (c < 0 ? !p.ver_vouta : !p.ver[c]) continue;
            xs.clear();
            ys.clear();
            for (size_t i = i0; i < p.hist.size(); i += paso) {
                const Punto &q = p.hist[i];
                xs.push_back(q.t);
                ys.push_back(c < 0 ? q.vouta : q.valido ? mv(p, q.adc[c]) : NAN);
            }
            char nombre[24];
            snprintf(nombre, sizeof nombre, c < 0 ? "VOUTA esperado" : "CH%d", c);
            ImPlot::PlotLine(nombre, xs.data(), ys.data(), (int)xs.size(),
                             ImPlotSpec(ImPlotProp_LineColor, c < 0 ? kBlanco : kColorCanal[c],
                                        ImPlotProp_LineWeight, c < 0 ? 1.0f : 1.8f));
        }
        ImPlot::EndPlot();
    }
}

static void interfaz(Panel &p)
{
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("panel", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_T)) {
        if (p.enl.activo()) p.enl.detener(); else iniciar(p);
    }
    const float f = ImGui::GetFontSize();
    barra(p);
    if (!p.aviso.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(kNaranja, "%s", p.aviso.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Separator();

    /* Tarjetas de los cuatro canales */
    const float esp = ImGui::GetStyle().ItemSpacing.x;
    const float ancho = (ImGui::GetContentRegionAvail().x - 3 * esp) / 4.0f;
    const float alto_tarjeta = f * 10.0f;
    for (unsigned c = 0; c < DAQ_ADC_CANALES; c++) {
        if (c > 0) ImGui::SameLine();
        tarjeta(p, c, ancho, alto_tarjeta);
    }

    /* Columna de controles y gráfica */
    const float ancho_panel = f * 24.0f;
    ImGui::BeginChild("controles", ImVec2(ancho_panel, 0), ImGuiChildFlags_Borders);
    panel_salida(p);
    panel_adc(p);
    panel_encoder(p);
    panel_enlace(p);
    panel_comprobaciones(p);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("grafica", ImVec2(0, 0));
    grafica(p, ImGui::GetContentRegionAvail().y);
    ImGui::EndChild();
    ImGui::End();
}

/* ---- Ventana ------------------------------------------------------------ */

static float escala_ventana(GLFWwindow *ventana)
{
    int vw, vh, fw, fh;
    glfwGetWindowSize(ventana, &vw, &vh);
    glfwGetFramebufferSize(ventana, &fw, &fh);
    if (fw > vw) return 1.0f;
    float x, y;
    glfwGetWindowContentScale(ventana, &x, &y);
    return x > 0.0f ? x : 1.0f;
}

static void estilo(float escala)
{
    ImGui::StyleColorsDark();
    ImGuiStyle &s = ImGui::GetStyle();
    s.WindowRounding = 0.0f;
    s.ChildRounding = 4.0f;
    s.FrameRounding = 3.0f;
    s.WindowPadding = ImVec2(12.0f, 12.0f);
    s.FramePadding = ImVec2(8.0f, 5.0f);
    s.ItemSpacing = ImVec2(10.0f, 8.0f);
    s.Colors[ImGuiCol_WindowBg] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
    s.Colors[ImGuiCol_ChildBg] = ImVec4(0.13f, 0.13f, 0.14f, 1.0f);
    s.ScaleAllSizes(escala);
    s.FontScaleDpi = escala;

    ImPlotStyle &ps = ImPlot::GetStyle();
    ps.Colors[ImPlotCol_PlotBg] = ImVec4(0.0f, 0.0f, 0.0f, 1.0f);
    ps.Colors[ImPlotCol_FrameBg] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
    ps.Colors[ImPlotCol_PlotBorder] = ImVec4(0.5f, 0.5f, 0.5f, 1.0f);
    ps.Colors[ImPlotCol_AxisGrid] = ImVec4(0.45f, 0.45f, 0.45f, 0.55f);
    ps.Colors[ImPlotCol_LegendBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.7f);
}

static ImFont *cargar_fuente(const char *const *rutas, float tam)
{
    ImGuiIO &io = ImGui::GetIO();
    for (; *rutas != NULL; rutas++) {
        FILE *f = fopen(*rutas, "rb");
        if (f == NULL) continue;
        fclose(f);
        ImFont *fuente = io.Fonts->AddFontFromFileTTF(*rutas, tam);
        if (fuente != NULL) return fuente;
    }
    return NULL;
}

static void guardar_captura(GLFWwindow *ventana, const char *ruta)
{
    int w, h;
    glfwGetFramebufferSize(ventana, &w, &h);
    std::vector<unsigned char> px((size_t)w * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    FILE *f = fopen(ruta, "wb");
    if (f == NULL) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = h - 1; y >= 0; y--) fwrite(&px[(size_t)y * w * 3], 1, (size_t)w * 3, f);
    fclose(f);
}

static void resumen(const Panel &p)
{
    const Contadores &c = p.e.c;
    printf("Tramas: %lu, errores: %lu, atrasos: %lu\n", c.tramas, prueba_errores(&c), p.atrasos);
    if (p.hay_mm && !p.hist.empty()) {
        for (unsigned k = 0; k < DAQ_ADC_CANALES; k++) {
            printf("  CH%u %6.0f mV (mín %.0f, máx %.0f)\n", k, mv(p, p.hist.back().adc[k]), mv(p, p.mn[k]),
                   mv(p, p.mx[k]));
        }
    }
}

static void uso(const char *programa)
{
    fprintf(stderr,
            "Uso: %s [-simulado] [-periodo us] [-reloj Hz] [-vref mV] [-com mV]\n"
            "       [-iniciar] [-salida] [-captura archivo.ppm]\n",
            programa);
}

int main(int argc, char **argv)
{
    Panel *p = new Panel;
    bool iniciar_al_abrir = false, salida = false;
    const char *captura = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-simulado")) {
            p->simulado = true;
        } else if (!strcmp(argv[i], "-periodo") && i + 1 < argc) {
            p->periodo_ms = atof(argv[++i]) * 1e-3;
        } else if (!strcmp(argv[i], "-reloj") && i + 1 < argc) {
            p->reloj = strtoul(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "-vref") && i + 1 < argc) {
            p->vref = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-com") && i + 1 < argc) {
            p->com = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-iniciar")) {
            iniciar_al_abrir = true;
        } else if (!strcmp(argv[i], "-salida")) {
            salida = true;
        } else if (!strcmp(argv[i], "-captura") && i + 1 < argc) {
            captura = argv[++i];
        } else {
            uso(argv[0]);
            return 2;
        }
    }

    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    int mx, my, mw = 0, mh = 0;
    glfwGetMonitorWorkarea(glfwGetPrimaryMonitor(), &mx, &my, &mw, &mh);
    GLFWwindow *ventana = glfwCreateWindow(mw > 0 ? mw * 8 / 10 : 1500, mh > 0 ? mh * 85 / 100 : 900,
                                           "Prueba de la fase 2 — DAQ-SPI", NULL, NULL);
    if (ventana == NULL) return 1;
    glfwMakeContextCurrent(ventana);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = NULL;
    float escala = escala_ventana(ventana);
    estilo(escala);
    static const char *const kFuentes[] = {
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/google-noto-vf/NotoSans[wght].ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        NULL,
    };
    if (cargar_fuente(kFuentes, 15.0f) == NULL) io.Fonts->AddFontDefault();
    ImGui_ImplGlfw_InitForOpenGL(ventana, true);
    ImGui_ImplOpenGL3_Init(NULL);

    if (iniciar_al_abrir) {
        iniciar(*p);
        if (salida) p->enl.salida = true;
    }
    const double t_abierto = glfwGetTime();
    double t_cuadro = 0.0;
    while (!glfwWindowShouldClose(ventana)) {
        glfwPollEvents();
        const float nueva = escala_ventana(ventana);
        if (nueva != escala) {
            escala = nueva;
            estilo(escala);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        actualizar(*p);
        interfaz(*p);
        ImGui::Render();
        int w, h;
        glfwGetFramebufferSize(ventana, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0.1f, 0.1f, 0.11f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (captura != NULL && glfwGetTime() - t_abierto > 5.0) {
            guardar_captura(ventana, captura);
            break;
        }
        glfwSwapBuffers(ventana);
        while (glfwGetTime() - t_cuadro < 1.0 / 60.0 - 0.0005) ImGui_ImplGlfw_Sleep(1);
        t_cuadro = glfwGetTime();
    }

    p->enl.detener();
    if (captura != NULL) {
        actualizar(*p);
        resumen(*p);
    }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(ventana);
    glfwTerminate();
    delete p;
    return 0;
}
