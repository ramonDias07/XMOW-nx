// XMOW 0.1.35 - CPU clock setting. See xmow_cpu_clock.h.
//
// Design (RECEITA-0.1.35.md, Feature 1): the rate is set with clkrst (PcvModuleId_CpuBus), the way the NFSU1 port does it,
// never with appletSetCpuBoostMode (FastLoad drops the GPU to 76.8 MHz, test 34). A worker pthread reads the CPU and GPU
// clocks once a second; while xmow_cpu_mhz > 0 it keeps the CPU at the wanted rate (the system or a resume from HOME can
// reset it) and watches for another tool (sys-clk / HorizonOC) that sets the CPU too: it then stops forcing, instead of
// fighting it every second.

#include "xmow_cpu_clock.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string_view>
#include <vector>

#include <pthread.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/switch_saltynx.h>

#include <switch.h>

REXCVAR_DEFINE_INT32(xmow_cpu_mhz, 1785, "XMOW",  // 0.1.36: default 1785 (was 0)
                     "CPU boost CEILING in MHz (clkrst), handheld and docked (default 1785): 0 = off (the port never touches the CPU clock), "
                     "1224, 1428, 1581 or 1785 (any other value becomes the nearest one). The CPU stays at the system's rate "
                     "and goes up to this clock only while the frame rate is below about 27 fps; it comes back by itself 3 s "
                     "after the need ends, when set to 0 and when the game closes. If sys-clk or HorizonOC also sets the CPU "
                     "the port pauses itself and keeps that clock. Live");
// 0.1.35e: the same ceiling mechanism for the GPU (clkrst PcvModuleId_GPU).
REXCVAR_DEFINE_INT32(xmow_gpu_boost_teto, 614, "XMOW",
                     "GPU boost CEILING in MHz (clkrst), handheld and docked: 0 = off, 614, 768 or 921 (any other value becomes "
                     "the nearest one). The GPU stays at the rate it has (the official GPU boost's 460, a HorizonOC profile, the "
                     "docked 768) and goes up to this clock only while the frame rate is below about 27 fps and the GPU is the "
                     "limit; it comes back by itself 3 s after the need ends, when set to 0 and when the game closes. Nothing "
                     "happens when the GPU already runs at or above the ceiling. If sys-clk or HorizonOC also sets the GPU the "
                     "port pauses that part. Live");
REXCVAR_DECLARE(bool, xmow_escala_auto);  // src/xmow_resolucao_interna.cpp

namespace rex::x360 {
extern std::atomic<uint64_t> g_xmow_gpu_ocupada_ns;  // sdk-g2 destinos.cpp (xmow 1039): GPU busy ns since start
}

namespace xmow::cpu_clock {
namespace {

using Reloj = std::chrono::steady_clock;

constexpr int kPermitidos[] = {0, 1224, 1428, 1581, 1785};
constexpr int kPermitidosGpu[] = {0, 614, 768, 921};
constexpr double kOcupadaMinPct = 85.0;  // 0.1.35e: GPU busy at or above this share of the time = the GPU is the limit
constexpr uint32_t kToleranciaHz = 5000000u;       // 5 MHz: the clock tables round differently
constexpr int64_t kVentanaOtroNs = 30000000000LL;  // 30 s
constexpr size_t kOtrosParaPausar = 3;             // another tool seen this many times in the window: pause
// 0.1.35b: no pause for resets back to the system's own rate (test 59: something puts the stock rate back about every second;
// the old 'any 6 changes in 30 s' pause stopped CPU CLOCK after ~6 s). Those are re-set at once, like the NFSU1 port does.
constexpr uint32_t kTickActivoNs = 250000000u;     // 0.25 s while the ceiling is on (need check)
constexpr uint32_t kTickBoostNs = 100000000u;      // 0.1 s while boosting (0.1.35d: the base rate comes back ~1x/s, test 60
                                                   // averaged ~1674 of 1785 with 0.25 s)
constexpr int64_t kEntreLogsNs = 5000000000LL;     // at most one change line per 5 s
constexpr int64_t kHuecoNs = 3000000000LL;         // ticks further apart than this: the console slept (resume)

std::atomic<uint32_t> g_gpu_mhz{0};
std::atomic<bool> g_pausado_pub{false};
std::atomic<bool> g_hilo_iniciado{false};
std::atomic<bool> g_salir{false};
std::atomic<bool> g_atexit{false};
std::atomic<uint32_t> g_resets{0};  // 0.1.35b: times the rate was found moved and set again (logged with each change line)

// 0.1.35c: demand signal written by Fotograma (ring thread), read by the worker.
constexpr float kAlfa = 0.2f;                       // ~8 frames
constexpr float kLimiteMs = 33.333f * 1.10f;        // average frame interval above this = below ~27 fps = need
constexpr float kMaxMuestraMs = 250.0f;             // one stall (loading, sleep) must not swamp the average
constexpr int64_t kNecesidadNs = 250000000LL;       // need must last this long to start a boost
constexpr int64_t kBoostMinNs = 2000000000LL;       // a boost stays at least 2 s
constexpr int64_t kSinNecesidadNs = 3000000000LL;   // and ends after 3 s without need
constexpr int64_t kResumenNs = 60000000000LL;       // counters line every 60 s
std::atomic<float> g_media_ms{0.0f};
std::atomic<float> g_main_ms{0.0f};
std::atomic<int64_t> g_necesita_desde{0};  // ns since when the average is above the limit, 0 = no need
std::atomic<bool> g_activo_pub{false};

std::mutex g_cerrojo;  // guards `g` and every clkrst call of the worker and of Restaurar
struct Estado {
  bool sujeto = false;      // we took the CPU rate (orig is the one to give back)
  uint32_t orig_hz = 0;
  int puesto_mhz = 0;       // the rate we asked for last (MHz), 0 = none
  int ultimo_quer = -1;     // xmow_cpu_mhz (normalized) at the last tick
  bool pausado = false;
  std::vector<int64_t> otros;   // ns of the changes to a value that is not the system's own
  std::vector<int64_t> todos;   // ns of every change away from what we set
  bool dock_conocido = false;
  bool dock = false;
  int64_t ultimo_tick_ns = 0;
  int64_t ultimo_log_ns = 0;
  // 0.1.35c: BOOST state (false = IDLE: the system's rate, the port touches nothing)
  bool boost = false;
  int64_t boost_desde_ns = 0;
  int64_t ultima_necesidad_ns = 0;
  int64_t boost_acum_ns = 0;      // time in BOOST in the current 60 s window
  int64_t ventana_ini_ns = 0;
  uint32_t resets_ini = 0;
} g;

// 0.1.35e: GPU boost state, independent of the CPU one (own base, timers and pause). Guarded by g_cerrojo.
struct EstadoGpu {
  bool boost = false;
  uint32_t base_hz = 0;       // the GPU rate read when the boost started (given back at the end)
  int puesto_mhz = 0;         // ceiling asked for
  int ultimo_quer = -1;
  bool pausado = false;
  std::vector<int64_t> otros;
  std::vector<int64_t> todos;
  bool dock_conocido = false;
  bool dock = false;
  int64_t boost_desde_ns = 0;
  int64_t ultima_necesidad_ns = 0;
  int64_t boost_acum_ns = 0;
} gg;
std::atomic<bool> g_gpu_activo_pub{false};
std::atomic<bool> g_gpu_pausado_pub{false};
std::atomic<float> g_ocupada_pct{-1.0f};  // GPU busy % over the last ~0.5 s, -1 = no measure
int64_t g_oc_t = 0;
uint64_t g_oc_ns = 0;

int64_t AhoraNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Reloj::now().time_since_epoch()).count();
}

// 0.1.35e: GPU ceiling, normalized the same way (logged once).
int NormalizarGpu(int32_t pedido) {
  int mejor = 0;
  int64_t dist = INT64_MAX;
  for (const int p : kPermitidosGpu) {
    const int64_t d = std::llabs(int64_t(pedido) - int64_t(p));
    if (d < dist) {
      dist = d;
      mejor = p;
    }
  }
  if (mejor != pedido) {
    static int32_t avisado = INT32_MIN;
    if (avisado != pedido) {
      avisado = pedido;
      REXLOG_WARN("[xmow clock] xmow_gpu_boost_teto {} is not an allowed value (0 / 614 / 768 / 921): using {}", pedido, mejor);
    }
  }
  return mejor;
}

// A value that is not allowed becomes the nearest allowed one (logged once).
int Normalizar(int32_t pedido) {
  int mejor = 0;
  int64_t dist = INT64_MAX;
  for (const int p : kPermitidos) {
    const int64_t d = std::llabs(int64_t(pedido) - int64_t(p));
    if (d < dist) {
      dist = d;
      mejor = p;
    }
  }
  if (mejor != pedido) {
    static int32_t avisado = INT32_MIN;
    if (avisado != pedido) {
      avisado = pedido;
      REXLOG_INFO("[xmow clock] xmow_cpu_mhz {} is not an allowed value (0 / 1224 / 1428 / 1581 / 1785): using {}", pedido,
                  mejor);
    }
  }
  return mejor;
}

// The CPU and GPU rates in Hz now (0 = could not read). One clkrst session at a time, opened, read and closed at once,
// and clkrstInitialize / clkrstExit around the call (reference counted by libnx): nothing is kept open between calls.
void LeerRelojes(uint32_t* cpu_hz, uint32_t* gpu_hz) {
  *cpu_hz = 0;
  *gpu_hz = 0;
  if (R_FAILED(clkrstInitialize())) return;
  static const PcvModuleId modulos[2] = {PcvModuleId_CpuBus, PcvModuleId_GPU};
  uint32_t* salidas[2] = {cpu_hz, gpu_hz};
  for (unsigned i = 0; i < 2; ++i) {
    ClkrstSession sesion{};
    if (R_SUCCEEDED(clkrstOpenSession(&sesion, modulos[i], 3))) {
      u32 hz = 0;
      if (R_SUCCEEDED(clkrstGetClockRate(&sesion, &hz))) *salidas[i] = hz;
      clkrstCloseSession(&sesion);
    }
  }
  clkrstExit();
}

// Sets the CPU rate. Same pattern: initialize, open, set, close, exit.
bool FijarCpu(uint32_t hz) {
  if (R_FAILED(clkrstInitialize())) return false;
  bool ok = false;
  ClkrstSession sesion{};
  if (R_SUCCEEDED(clkrstOpenSession(&sesion, PcvModuleId_CpuBus, 3))) {
    ok = R_SUCCEEDED(clkrstSetClockRate(&sesion, hz));
    clkrstCloseSession(&sesion);
  }
  clkrstExit();
  return ok;
}

// 0.1.35e: sets the GPU rate. Same pattern: initialize, open, set, close, exit.
bool FijarGpu(uint32_t hz) {
  if (R_FAILED(clkrstInitialize())) return false;
  bool ok = false;
  ClkrstSession sesion{};
  if (R_SUCCEEDED(clkrstOpenSession(&sesion, PcvModuleId_GPU, 3))) {
    ok = R_SUCCEEDED(clkrstSetClockRate(&sesion, hz));
    clkrstCloseSession(&sesion);
  }
  clkrstExit();
  return ok;
}

// 0.1.35e: both clocks read at most once per tick, only when a path needs them.
struct Lecturas {
  bool hecho = false;
  uint32_t cpu = 0, gpu = 0;
  void Leer() {
    if (hecho) return;
    hecho = true;
    LeerRelojes(&cpu, &gpu);
  }
};

// 0.1.35e: GPU busy share from the renderer's GPU timestamps (g_xmow_gpu_ocupada_ns, always counted): busy ns / wall ns over
// windows of about 0.5 s. -1 = no measure (the counter did not move: menus, loading).
void MuestrearOcupada(int64_t ahora) {
  const uint64_t ns = rex::x360::g_xmow_gpu_ocupada_ns.load(std::memory_order_relaxed);
  if (g_oc_t == 0 || ahora - g_oc_t > kHuecoNs) {
    g_oc_t = ahora;
    g_oc_ns = ns;
    g_ocupada_pct.store(-1.0f, std::memory_order_relaxed);
    return;
  }
  if (ahora - g_oc_t < 500000000LL) return;
  const double pct = 100.0 * double(ns - g_oc_ns) / double(ahora - g_oc_t);
  g_ocupada_pct.store(ns == g_oc_ns ? -1.0f : float(std::min(pct, 100.0)), std::memory_order_relaxed);
  g_oc_t = ahora;
  g_oc_ns = ns;
}

bool Cerca(uint32_t a, uint32_t b) { return (a > b ? a - b : b - a) <= kToleranciaHz; }

void Podar(std::vector<int64_t>& v, int64_t ahora) {
  std::erase_if(v, [ahora](int64_t t) { return ahora - t > kVentanaOtroNs; });
}

// A line for a real change, at most one per 5 s (the pause line does not use this).
void LogCambio(int64_t ahora, uint32_t antes_hz, int nuevo_mhz, const char* razon, bool ok) {
  if (g.ultimo_log_ns != 0 && ahora - g.ultimo_log_ns < kEntreLogsNs) return;
  g.ultimo_log_ns = ahora;
  if (ok) {
    REXLOG_INFO("[xmow clock] CPU {} -> {} MHz ({}; {} re-sets so far)", antes_hz / 1000000u, nuevo_mhz, razon,
                g_resets.load(std::memory_order_relaxed));
  } else {
    REXLOG_WARN("[xmow clock] CPU {} -> {} MHz ({}): clkrst REFUSED the rate", antes_hz / 1000000u, nuevo_mhz, razon);
  }
}

// The CPU part of a tick (0.1.35d behaviour). Holds g_cerrojo. `permitir` (0.1.35e): the routing between the CPU and the GPU
// boost allows this one to START a boost now (an active boost is never affected).
void TickCpu(int quer, bool automatico, int64_t ahora, bool hueco, Lecturas& lec, bool permitir) {
  if (quer != g.ultimo_quer) {
    g.ultimo_quer = quer;
    g.pausado = false;  // the pause ends only when the cvar changes
    g_pausado_pub.store(false);
    g.otros.clear();
    g.todos.clear();
  }

  if (quer == 0) {
    if (g.sujeto) {
      if (!g.pausado && g.orig_hz != 0) {
        const bool ok = FijarCpu(g.orig_hz);
        LogCambio(ahora, uint32_t(g.puesto_mhz) * 1000000u, int(g.orig_hz / 1000000u), "restored", ok);
      }
      g.sujeto = false;
      g.puesto_mhz = 0;
    }
    g.boost = false;
    g_activo_pub.store(false);
    g.ventana_ini_ns = 0;
    if (!automatico) return;
  }

  // 0.1.35c: IDLE = the system's rate. Clocks are read only when the AUTO resolution needs the GPU MHz, or while holding
  // the ceiling (or about to take it).
  const bool necesidad_larga =
      quer > 0 && !g.pausado && g_necesita_desde.load(std::memory_order_relaxed) != 0 &&
      ahora - g_necesita_desde.load(std::memory_order_relaxed) >= kNecesidadNs;
  if (quer > 0 && !g.pausado && !automatico && !g.boost && !necesidad_larga) {
    // IDLE: nothing to read, nothing to set (the 60 s counters are kept by Tick).
    return;
  }

  lec.Leer();
  const uint32_t cpu = lec.cpu, gpu = lec.gpu;
  if (gpu != 0 && !gg.boost) g_gpu_mhz.store(gpu / 1000000u);  // 0.1.35e: the BASE rate, never a boosted one
  if (quer == 0 || g.pausado) return;

  // 0.1.35c: the IDLE <-> BOOST decision (the 60 s counters are kept by Tick).
  const bool hay_necesidad = g_necesita_desde.load(std::memory_order_relaxed) != 0;
  if (g.boost) {
    if (hay_necesidad) g.ultima_necesidad_ns = ahora;
    if (ahora - g.boost_desde_ns >= kBoostMinNs && ahora - g.ultima_necesidad_ns >= kSinNecesidadNs) {
      // BOOST -> IDLE: the system's rate comes back once.
      const bool ok = g.orig_hz != 0 ? FijarCpu(g.orig_hz) : true;
      REXLOG_WARN("[xmow clock] boost off after {:.1f} s (CPU -> {} MHz{})", double(ahora - g.boost_desde_ns) / 1e9,
                  g.orig_hz / 1000000u, ok ? "" : ", REFUSED");
      g.boost = false;
      g.sujeto = false;
      g.puesto_mhz = 0;
      g_activo_pub.store(false);
      return;
    }
  } else if (necesidad_larga && permitir) {
    // IDLE -> BOOST: remember the system's rate and go up to the ceiling.
    if (cpu == 0) return;
    // 0.1.35d (test 60): on top of the current rate, whoever set it (the system's 1020, or a sys-clk / HorizonOC profile,
    // e.g. 1428): boost up to the ceiling and come back to that same rate, like the NFSU1 port. Nothing to do when the
    // CPU already runs at or above the ceiling.
    if (cpu + kToleranciaHz >= uint32_t(quer) * 1000000u) return;
    g.boost = true;
    g.boost_desde_ns = ahora;
    g.ultima_necesidad_ns = ahora;
    g.sujeto = true;
    g.orig_hz = cpu;
    g.puesto_mhz = 0;
    g_activo_pub.store(true);
    REXLOG_WARN("[xmow clock] boost on (avg {:.1f} ms) -> CPU {} MHz", g_media_ms.load(std::memory_order_relaxed), quer);
  } else {
    return;
  }

  const bool dock = rex::ui::switch_saltynx::EnBaseEfectiva();
  const bool cambio_dock = g.dock_conocido && dock != g.dock;
  g.dock_conocido = true;
  g.dock = dock;
  if (cpu == 0) return;  // no read: nothing to compare

  const uint32_t quer_hz = uint32_t(quer) * 1000000u;
  const char* razon = nullptr;
  if (!g.sujeto) {
    g.sujeto = true;
    g.orig_hz = cpu;
    razon = "start";
  } else if (g.puesto_mhz == 0) {
    razon = "boost";  // just entered BOOST (logged by the boost on line)
  } else if (g.puesto_mhz != quer) {
    razon = "menu";
  } else if (!Cerca(cpu, quer_hz)) {
    // The rate moved away from what we set. Back to the system's own value (the original one) or right after a dock
    // change or a resume from sleep = the system reset it: set it again. Any other value = another tool.
    const bool sistema = Cerca(cpu, g.orig_hz) || cambio_dock || hueco;
    g.todos.push_back(ahora);
    if (!sistema) g.otros.push_back(ahora);
    Podar(g.todos, ahora);
    Podar(g.otros, ahora);
    if (g.otros.size() >= kOtrosParaPausar) {
      g.pausado = true;
      g_pausado_pub.store(true);
      REXLOG_WARN("[xmow clock] another clock tool (sys-clk / HorizonOC) is setting the CPU: CPU CLOCK paused, it keeps its "
                  "clock");
      return;
    }
    razon = cambio_dock ? "docked change" : hueco ? "resumed" : sistema ? "reset to the stock rate" : "changed by another tool";
    g_resets.fetch_add(1, std::memory_order_relaxed);
  }
  if (!razon) return;
  if (Cerca(cpu, quer_hz)) {
    g.puesto_mhz = quer;  // already there: nothing to set
    return;
  }
  const bool ok = FijarCpu(quer_hz);
  g.puesto_mhz = quer;  // asked (a refusal shows up as another change at the next tick and is counted)
  if (ok && std::string_view(razon) == "boost") return;  // the "boost on" line already says it
  LogCambio(ahora, cpu, quer, razon, ok);
}

// 0.1.35e: the GPU part of a tick. Holds g_cerrojo. `permitir`: the routing allows a boost to START now.
void TickGpu(int quer, int64_t ahora, bool hueco, Lecturas& lec, bool permitir) {
  if (quer != gg.ultimo_quer) {
    gg.ultimo_quer = quer;
    gg.pausado = false;  // the pause ends only when the cvar changes
    g_gpu_pausado_pub.store(false);
    gg.otros.clear();
    gg.todos.clear();
  }
  if (quer == 0) {
    if (gg.boost) {
      if (!gg.pausado && gg.base_hz != 0) {
        const bool ok = FijarGpu(gg.base_hz);
        REXLOG_WARN("[xmow clock] GPU boost off (set to 0) (GPU -> {} MHz{})", gg.base_hz / 1000000u, ok ? "" : ", REFUSED");
      }
      gg.boost = false;
      g_gpu_activo_pub.store(false);
    }
    return;
  }
  if (gg.pausado) return;
  const uint32_t quer_hz = uint32_t(quer) * 1000000u;
  const bool hay_necesidad = g_necesita_desde.load(std::memory_order_relaxed) != 0;

  if (!gg.boost) {
    if (!permitir) return;
    lec.Leer();
    if (lec.gpu == 0 || lec.gpu + kToleranciaHz >= quer_hz) return;  // nothing to do at or above the ceiling
    gg.base_hz = lec.gpu;
    g_gpu_mhz.store(lec.gpu / 1000000u);  // the base, for the AUTO resolution
    gg.boost = true;
    gg.boost_desde_ns = ahora;
    gg.ultima_necesidad_ns = ahora;
    gg.otros.clear();
    gg.todos.clear();
    gg.dock = rex::ui::switch_saltynx::EnBaseEfectiva();
    gg.dock_conocido = true;
    const float oc = g_ocupada_pct.load(std::memory_order_relaxed);
    const bool ok = FijarGpu(quer_hz);
    gg.puesto_mhz = quer;
    g_gpu_activo_pub.store(true);
    if (oc >= 0.0f) {
      REXLOG_WARN("[xmow clock] GPU boost on (avg {:.1f} ms, GPU busy {:.0f}%) -> GPU {} MHz{}",
                  g_media_ms.load(std::memory_order_relaxed), oc, quer, ok ? "" : " (clkrst REFUSED)");
    } else {
      REXLOG_WARN("[xmow clock] GPU boost on (avg {:.1f} ms) -> GPU {} MHz{}", g_media_ms.load(std::memory_order_relaxed), quer,
                  ok ? "" : " (clkrst REFUSED)");
    }
    return;
  }

  // BOOST
  if (hay_necesidad) gg.ultima_necesidad_ns = ahora;
  const bool dock = rex::ui::switch_saltynx::EnBaseEfectiva();
  if (gg.dock_conocido && dock != gg.dock) {
    // Docked <-> handheld: the system sets its own GPU rate; the base is no longer valid. End without writing anything.
    gg.dock = dock;
    gg.boost = false;
    g_gpu_activo_pub.store(false);
    REXLOG_WARN("[xmow clock] GPU boost off (dock change after {:.1f} s)", double(ahora - gg.boost_desde_ns) / 1e9);
    return;
  }
  if (ahora - gg.boost_desde_ns >= kBoostMinNs && ahora - gg.ultima_necesidad_ns >= kSinNecesidadNs) {
    const bool ok = gg.base_hz != 0 ? FijarGpu(gg.base_hz) : true;
    REXLOG_WARN("[xmow clock] GPU boost off after {:.1f} s (GPU -> {} MHz{})", double(ahora - gg.boost_desde_ns) / 1e9,
                gg.base_hz / 1000000u, ok ? "" : ", REFUSED");
    gg.boost = false;
    g_gpu_activo_pub.store(false);
    return;
  }
  lec.Leer();
  if (lec.gpu == 0) return;
  if (gg.puesto_mhz != quer) {  // the ceiling was changed in the menu while boosting
    if (lec.gpu != 0 && gg.base_hz + kToleranciaHz >= quer_hz) {
      if (gg.base_hz != 0) FijarGpu(gg.base_hz);
      gg.boost = false;
      g_gpu_activo_pub.store(false);
      return;
    }
    FijarGpu(quer_hz);
    gg.puesto_mhz = quer;
    return;
  }
  if (!Cerca(lec.gpu, quer_hz)) {
    // Back to the base = the system / a tool reset it: set it again at once. Any other value = another tool.
    const bool sistema = Cerca(lec.gpu, gg.base_hz) || hueco;
    gg.todos.push_back(ahora);
    if (!sistema) gg.otros.push_back(ahora);
    Podar(gg.todos, ahora);
    Podar(gg.otros, ahora);
    if (gg.otros.size() >= kOtrosParaPausar) {
      gg.pausado = true;
      g_gpu_pausado_pub.store(true);
      REXLOG_WARN("[xmow clock] another clock tool (sys-clk / HorizonOC) is setting the GPU: GPU BOOST paused, it keeps its "
                  "clock");
      return;
    }
    g_resets.fetch_add(1, std::memory_order_relaxed);
    if (!FijarGpu(quer_hz)) REXLOG_WARN("[xmow clock] GPU -> {} MHz: clkrst REFUSED the rate", quer);
  }
}

// One tick of the worker. Holds g_cerrojo while it works.
void Tick() {
  const int quer = Normalizar(REXCVAR_GET(xmow_cpu_mhz));
  const int quer_gpu = NormalizarGpu(REXCVAR_GET(xmow_gpu_boost_teto));
  const bool automatico = REXCVAR_GET(xmow_escala_auto);
  std::lock_guard<std::mutex> cerrojo(g_cerrojo);
  if (g_salir.load()) return;
  const int64_t ahora = AhoraNs();
  const bool hueco = g.ultimo_tick_ns != 0 && ahora - g.ultimo_tick_ns > kHuecoNs;
  const int64_t dt_ns = g.ultimo_tick_ns != 0 && !hueco ? ahora - g.ultimo_tick_ns : 0;
  g.ultimo_tick_ns = ahora;

  if (quer > 0 || quer_gpu > 0) {
    MuestrearOcupada(ahora);
  } else {
    g_oc_t = 0;
  }
  if (g.boost) g.boost_acum_ns += dt_ns;
  if (gg.boost) gg.boost_acum_ns += dt_ns;

  // Routing (0.1.35e): when a need has lasted, which boost starts. The GPU gets it when it is the limit (GPU busy at or above
  // 85 %); otherwise the CPU; with only one ceiling on (or only one able to rise) that one; with both on and no GPU busy
  // measure, both together.
  const int64_t desde = g_necesita_desde.load(std::memory_order_relaxed);
  const bool necesidad_larga = desde != 0 && ahora - desde >= kNecesidadNs;
  bool permitir_cpu = true, permitir_gpu = false;
  Lecturas lec;
  if (quer_gpu > 0 && !gg.pausado && !gg.boost && necesidad_larga) {
    lec.Leer();
    const bool cpu_puede = quer > 0 && !g.pausado && (g.boost || (lec.cpu != 0 && lec.cpu + kToleranciaHz < uint32_t(quer) * 1000000u));
    const bool gpu_puede = lec.gpu != 0 && lec.gpu + kToleranciaHz < uint32_t(quer_gpu) * 1000000u;
    const float oc = g_ocupada_pct.load(std::memory_order_relaxed);
    if (gpu_puede && cpu_puede) {
      if (oc < 0.0f) {
        permitir_gpu = true;  // no measure: both together
      } else if (oc >= kOcupadaMinPct) {
        permitir_gpu = true;
        permitir_cpu = false;  // the GPU is the limit
      }
    } else if (gpu_puede) {
      permitir_gpu = true;
      permitir_cpu = false;
    }
  } else if (gg.boost && quer > 0 && necesidad_larga && !g.boost) {
    // The GPU boost is already up: the CPU only joins when the GPU is not the limit any more.
    const float oc = g_ocupada_pct.load(std::memory_order_relaxed);
    permitir_cpu = oc >= 0.0f && oc < kOcupadaMinPct;
  }
  TickCpu(quer, automatico, ahora, hueco, lec, permitir_cpu);
  TickGpu(quer_gpu, ahora, hueco, lec, permitir_gpu && necesidad_larga);

  if (!automatico && quer == 0 && quer_gpu == 0) g_gpu_mhz.store(0);

  // 60 s counters of both boosts.
  if (quer == 0 && quer_gpu == 0) {
    g.ventana_ini_ns = 0;
    g.boost_acum_ns = 0;
    gg.boost_acum_ns = 0;
  } else {
    if (g.ventana_ini_ns == 0) {
      g.ventana_ini_ns = ahora;
      g.resets_ini = g_resets.load();
    }
    if (ahora - g.ventana_ini_ns >= kResumenNs) {
      const double lapso = double(ahora - g.ventana_ini_ns);
      REXLOG_WARN("[xmow clock] CPU boost {:.0f} %, GPU boost {:.0f} % of the time, {} re-sets",
                  100.0 * double(g.boost_acum_ns) / lapso, 100.0 * double(gg.boost_acum_ns) / lapso,
                  g_resets.load() - g.resets_ini);
      g.ventana_ini_ns = ahora;
      g.resets_ini = g_resets.load();
      g.boost_acum_ns = 0;
      gg.boost_acum_ns = 0;
    }
  }
}

void* Hilo(void*) {
  while (!g_salir.load()) {
    Tick();
    const bool activo = (REXCVAR_GET(xmow_cpu_mhz) > 0 && !g_pausado_pub.load(std::memory_order_relaxed)) ||
                        (REXCVAR_GET(xmow_gpu_boost_teto) > 0 && !g_gpu_pausado_pub.load(std::memory_order_relaxed));
    svcSleepThread(Activo() || GpuActivo() ? uint64_t(kTickBoostNs) : activo ? uint64_t(kTickActivoNs) : 1000000000ULL);
  }
  return nullptr;
}

void AlSalir() { Restaurar(); }

}  // namespace

void Sondear() {
  if (g_hilo_iniciado.load(std::memory_order_relaxed)) return;
  if (REXCVAR_GET(xmow_cpu_mhz) <= 0 && REXCVAR_GET(xmow_gpu_boost_teto) <= 0 && !REXCVAR_GET(xmow_escala_auto)) return;
  if (g_hilo_iniciado.exchange(true)) return;
  if (!g_atexit.exchange(true)) std::atexit(AlSalir);
  pthread_t hilo;
  const int rc = pthread_create(&hilo, nullptr, Hilo, nullptr);
  if (rc != 0) {
    REXLOG_WARN("[xmow clock] pthread_create failed ({}): CPU CLOCK and AUTO resolution not active", rc);
    g_hilo_iniciado.store(false);
    return;
  }
  pthread_detach(hilo);
}

void Restaurar() {
  std::lock_guard<std::mutex> cerrojo(g_cerrojo);
  g_salir.store(true);  // the worker does not set anything after this
  if (g.sujeto && !g.pausado && g.orig_hz != 0) {
    const bool ok = FijarCpu(g.orig_hz);
    REXLOG_INFO("[xmow clock] CPU -> {} MHz (restored at exit{})", g.orig_hz / 1000000u, ok ? "" : ", REFUSED");
  }
  g.sujeto = false;
  g.puesto_mhz = 0;
  // 0.1.35e: the GPU base rate comes back too.
  if (gg.boost && !gg.pausado && gg.base_hz != 0) {
    const bool ok = FijarGpu(gg.base_hz);
    REXLOG_WARN("[xmow clock] GPU -> {} MHz (restored at exit{})", gg.base_hz / 1000000u, ok ? "" : ", REFUSED");
  }
  gg.boost = false;
  g_gpu_activo_pub.store(false);
}

uint32_t GpuMhz() { return g_gpu_mhz.load(std::memory_order_relaxed); }

bool Pausado() { return g_pausado_pub.load(std::memory_order_relaxed); }

bool Activo() { return g_activo_pub.load(std::memory_order_relaxed); }

bool GpuActivo() { return g_gpu_activo_pub.load(std::memory_order_relaxed); }

bool GpuPausado() { return g_gpu_pausado_pub.load(std::memory_order_relaxed); }

void Fotograma(float ms_cpu_main, float ms_frame) {
  // Only atomics: no IPC, no locks, no allocation. Single writer (the ring thread).
  if (REXCVAR_GET(xmow_cpu_mhz) <= 0 && REXCVAR_GET(xmow_gpu_boost_teto) <= 0) {
    if (g_necesita_desde.load(std::memory_order_relaxed) != 0) g_necesita_desde.store(0, std::memory_order_relaxed);
    g_media_ms.store(0.0f, std::memory_order_relaxed);
    return;
  }
  if (!(ms_frame > 0.0f)) return;
  if (ms_frame > kMaxMuestraMs) ms_frame = kMaxMuestraMs;
  const float previa = g_media_ms.load(std::memory_order_relaxed);
  const float media = previa <= 0.0f ? ms_frame : previa + kAlfa * (ms_frame - previa);
  g_media_ms.store(media, std::memory_order_relaxed);
  g_main_ms.store(ms_cpu_main, std::memory_order_relaxed);
  if (media > kLimiteMs) {
    if (g_necesita_desde.load(std::memory_order_relaxed) == 0) g_necesita_desde.store(AhoraNs(), std::memory_order_relaxed);
  } else if (g_necesita_desde.load(std::memory_order_relaxed) != 0) {
    g_necesita_desde.store(0, std::memory_order_relaxed);
  }
}

}  // namespace xmow::cpu_clock
