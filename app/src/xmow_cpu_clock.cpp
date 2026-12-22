// XMOW 0.1.35 - CPU clock setting. See xmow_cpu_clock.h.
//
// Design (RECEITA-0.1.35.md, Feature 1): the rate is set with clkrst (PcvModuleId_CpuBus), the way the NFSU1 port does it,
// never with appletSetCpuBoostMode (FastLoad drops the GPU to 76.8 MHz, test 34). A worker pthread reads the CPU and GPU
// clocks once a second; while xmow_cpu_mhz > 0 it keeps the CPU at the wanted rate (the system or a resume from HOME can
// reset it) and watches for another tool (sys-clk / HorizonOC) that sets the CPU too: it then stops forcing, instead of
// fighting it every second.
//
// 1.0.2 (12/12, the ports' common rule, reference gears2-nx gow2_clock.cpp): CPU BOOST and GPU BOOST follow their own LOAD,
// not the frame rate:
//  - the GPU load is the driver's own counter (nvhost-ctrl-gpu PMU_GET_GPU_LOAD); the CPU load is the busiest of the game's
//    three cores (idle ticks read by a tiny sampler thread pinned to each core);
//  - at the base clock, 1 s at >= 90 % (CPU) / 99 % (GPU) load starts that boost (up to the ceiling);
//  - every 3 s of boost the load is checked again: the load at the boosted clock scaled to the base clock
//    (load x ceiling / base) still >= the limit = the base clock would still be saturated: the boost stays; else back;
//  - each boost decides alone (the old 85 % GPU-busy routing between them is gone);
//  - while the CPU boost is on, the CPU alone is checked every 0.05 s (the system puts its base rate back 2-3 times a
//    second without a HorizonOC profile); the GPU every 0.1 s;
//  - without a load measure (the counter refused) that boost falls back to the old frame-rate rule.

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

REXCVAR_DEFINE_INT32(xmow_cpu_mhz, 1428, "XMOW",  // 1.1.0: default 1428 (user config; 1785 since 0.1.36)
                     "CPU boost CEILING in MHz (clkrst), handheld and docked (default 1428): 0 = off (the port never touches the CPU clock), "
                     "1224, 1428, 1581 or 1785 (any other value becomes the nearest one). The CPU stays at the system's rate "
                     "and goes up to this clock when its busiest core is at 90 % load for 1 s; every 3 s the load is checked "
                     "again and the CPU comes back when the base clock would no longer be saturated, when set to 0 and when "
                     "the game closes. If sys-clk or HorizonOC also sets the CPU the port pauses itself and keeps that clock. "
                     "Live");
// 0.1.35e: the same ceiling mechanism for the GPU (clkrst PcvModuleId_GPU).
REXCVAR_DEFINE_INT32(xmow_gpu_boost_teto, 0, "XMOW",
                     "GPU boost CEILING in MHz (clkrst), handheld and docked: 0 = off, 614 or 768 (any other value becomes "
                     "the nearest one). The GPU stays at the rate it has (the official GPU boost's 460, a HorizonOC profile, the "
                     "docked 768) and goes up to this clock when the GPU load is 99 % for 1 s; every 3 s the load is checked "
                     "again and the GPU comes back when the base clock would no longer be saturated, when set to 0 and when "
                     "the game closes. Nothing happens when the GPU already runs at or above the ceiling. If sys-clk or "
                     "HorizonOC also sets the GPU the port pauses that part. Live");
REXCVAR_DECLARE(bool, xmow_escala_auto);  // src/xmow_resolucao_interna.cpp

namespace xmow::cpu_clock {
namespace {

using Reloj = std::chrono::steady_clock;

constexpr int kPermitidos[] = {0, 1224, 1428, 1581, 1785};
constexpr int kPermitidosGpu[] = {0, 614, 768};  // 1.0.2: up to 768 (the ports' common rule)
constexpr uint32_t kToleranciaHz = 5000000u;       // 5 MHz: the clock tables round differently
// 1.0.2 (gears2-nx): below this GPU rate the reading is a temporary system one (FastLoad drops the GPU to 76.8 MHz): no
// boost starts from it, and it never counts as another tool.
constexpr uint32_t kGpuPisoHz = 300000000u;
// 1.0.2: the load rule (the ports' common rule since 12/12).
constexpr double kCargaGpuPct = 99.0;               // GPU saturated
constexpr double kCargaCpuPct = 90.0;               // CPU: busiest core at 90 %
constexpr int64_t kVentanaInicioNs = 1000000000LL;  // 1 s saturated at the base clock starts a boost
constexpr int64_t kRevisionNs = 3000000000LL;       // a boost is checked again every 3 s
constexpr int kNucleos = 3;                         // the cores an application runs on
constexpr int64_t kMuestreadorNs = 100000000LL;     // each core's idle ticks read every 0.1 s
constexpr uint32_t kTickCpuBoostNs = 50000000u;     // 0.05 s while the CPU boost is on (CPU-only read)
constexpr int64_t kLecturaGpuNs = 100000000LL;      // the GPU rate is read at most every 0.1 s while boosting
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

// 0.1.35c: frame-rate signal written by Fotograma (ring thread), read by the worker. 1.0.2: only the fallback when a load
// measure is missing.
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
// 1.0.3 (common menu rule, LP3 t92, 13/12): a real frame-rate drop also starts both boosts even with the load below
// the limit (average below ~24 fps for 1 s), and a boost is never ended while the average is below ~24 fps (user 13/12).
constexpr float kBajoMs = 1000.0f / 24.0f;
constexpr float kMuyBajoMs = 1000.0f / 24.0f;  // same as kBajoMs (user 13/12: 24 in every port)
std::atomic<int64_t> g_bajo_desde{0};     // ns since when the average is below ~24 fps, 0 = not low
std::atomic<bool> g_muy_bajo{false};      // the average is below ~24 fps now
std::atomic<bool> g_activo_pub{false};

// 1.0.2: time-weighted average of a load (%).
struct Carga {
  double suma = 0.0;
  int64_t t = 0;
  void Sumar(double v, int64_t dt) {
    suma += v * double(dt);
    t += dt;
  }
  double Media() const { return t > 0 ? suma / double(t) : -1.0; }
  void Reiniciar() {
    suma = 0.0;
    t = 0;
  }
};

std::mutex g_cerrojo;  // guards `g`, `gg` and every clkrst call of the worker and of Restaurar
struct Estado {
  bool sujeto = false;      // we took the CPU rate (orig is the one to give back)
  uint32_t orig_hz = 0;
  int puesto_mhz = 0;       // the rate we asked for last (MHz), 0 = none
  int ultimo_quer = -1;     // xmow_cpu_mhz (normalized) at the last tick
  bool pausado = false;
  std::vector<int64_t> otros;   // ns of the changes to a value that is not the base
  std::vector<int64_t> todos;   // ns of every change away from what we set
  bool dock_conocido = false;
  bool dock = false;
  int64_t ultimo_tick_ns = 0;
  int64_t ultimo_log_ns = 0;
  bool boost = false;       // false = IDLE: the base rate, the port touches nothing
  int64_t boost_desde_ns = 0;
  int64_t ultima_necesidad_ns = 0;
  Carga carga;              // 1.0.2: the load since the last decision
  Carga minuto;             // 1.0.2: the load over the 60 s summary window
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
  int64_t ultima_lectura_ns = 0;
  Carga carga;
  Carga minuto;
  int64_t boost_acum_ns = 0;
} gg;
std::atomic<bool> g_gpu_activo_pub{false};
std::atomic<bool> g_gpu_pausado_pub{false};

int64_t AhoraNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Reloj::now().time_since_epoch()).count();
}

// ---- 1.0.2: load measures (gears2-nx gow2_clock.cpp) ----
// CPU: one sampler thread pinned to each of the game's cores reads that core's idle ticks (the kernel gives them only to a
// thread running on that core) every 0.1 s; the worker turns two readings into the share of time the core was busy.
struct MuestraNucleo {
  std::atomic<uint64_t> tick{0};
  std::atomic<uint64_t> ocioso{0};
};
MuestraNucleo g_nucleo[kNucleos];
struct UltimaNucleo {
  uint64_t tick = 0, ocioso = 0;
};
UltimaNucleo g_nucleo_ultima[kNucleos];
int g_medida_cpu = 0;  // 0 not known yet, 1 ok, -1 none (worker only)
int64_t g_medida_cpu_desde = 0;
int g_medida_gpu = 0;  // 0 not opened yet, 1 ok, -1 none (worker only)
Thread g_muestreador[kNucleos];
u32 g_nv_fd = 0;

void Muestreador(void* arg) {
  const int c = int(reinterpret_cast<intptr_t>(arg));
  while (!g_salir.load(std::memory_order_relaxed)) {
    u64 ocioso = 0;
    if (R_SUCCEEDED(svcGetInfo(&ocioso, InfoType_IdleTickCount, INVALID_HANDLE, UINT64_MAX))) {
      g_nucleo[c].ocioso.store(ocioso, std::memory_order_relaxed);
      g_nucleo[c].tick.store(svcGetSystemTick(), std::memory_order_release);
    }
    svcSleepThread(kMuestreadorNs);
  }
}

void IniciarMuestreadores() {
  for (int c = 0; c < kNucleos; ++c) {
    // Priority 0x20 (above the game's usual 0x2C): a few microseconds every 0.1 s, so a busy core still gets its reading.
    Result rc = threadCreate(&g_muestreador[c], Muestreador, reinterpret_cast<void*>(intptr_t(c)), nullptr, 0x4000, 0x20, c);
    if (R_SUCCEEDED(rc)) rc = threadStart(&g_muestreador[c]);
    if (R_FAILED(rc)) REXLOG_WARN("[xmow clock] CPU load sampler on core {} did not start (0x{:X})", c, unsigned(rc));
  }
}

// The busiest core's busy share (%) since the previous call; -2 = measured, but no new reading since the previous call;
// -1 = no measure (the frame-rate fallback).
double CargaCpu(int64_t ahora) {
  if (g_medida_cpu < 0) return -1.0;
  double mayor = -1.0;
  for (int c = 0; c < kNucleos; ++c) {
    uint64_t t = g_nucleo[c].tick.load(std::memory_order_acquire);
    uint64_t i = g_nucleo[c].ocioso.load(std::memory_order_relaxed);
    if (g_nucleo[c].tick.load(std::memory_order_acquire) != t) {  // written in between: read again
      t = g_nucleo[c].tick.load(std::memory_order_acquire);
      i = g_nucleo[c].ocioso.load(std::memory_order_relaxed);
    }
    if (t == 0) continue;
    UltimaNucleo& u = g_nucleo_ultima[c];
    if (u.tick == 0 || t < u.tick || i < u.ocioso) {
      u = {t, i};
      continue;
    }
    if (t == u.tick) continue;  // no new reading yet (the worker ticks faster than the sampler while boosting)
    const double ocupado = 100.0 * (1.0 - double(i - u.ocioso) / double(t - u.tick));
    mayor = std::max(mayor, std::clamp(ocupado, 0.0, 100.0));
    u = {t, i};
  }
  if (g_medida_cpu == 0) {
    if (g_medida_cpu_desde == 0) g_medida_cpu_desde = ahora;
    if (mayor >= 0.0) {
      g_medida_cpu = 1;
      REXLOG_WARN("[xmow clock] CPU load measure: per-core idle ticks OK (busiest core {:.0f}%)", mayor);
    } else if (ahora - g_medida_cpu_desde > 3000000000LL) {
      g_medida_cpu = -1;
      REXLOG_WARN("[xmow clock] CPU load measure: NONE (no idle ticks in 3 s): CPU BOOST follows the frame rate");
    }
  }
  if (mayor < 0.0 && g_medida_cpu >= 0) return -2.0;
  return mayor;
}

// The GPU load (%) from the driver; -1 = no measure.
double CargaGpu() {
  if (g_medida_gpu < 0) return -1.0;
  if (g_medida_gpu == 0) {
    Result rc = nvInitialize();  // reference counted: deko3d holds it already
    if (R_SUCCEEDED(rc)) {
      rc = nvOpen(&g_nv_fd, "/dev/nvhost-ctrl-gpu");
      if (R_FAILED(rc)) nvExit();
    }
    if (R_FAILED(rc)) {
      g_medida_gpu = -1;
      REXLOG_WARN("[xmow clock] GPU load measure: NONE (nvhost-ctrl-gpu 0x{:X}): GPU BOOST follows the frame rate",
                  unsigned(rc));
      return -1.0;
    }
    g_medida_gpu = 1;
  }
  u32 carga = 0;  // per mille
  const Result rc = nvIoctl(g_nv_fd, 0x80044715u, &carga);  // NVGPU_GPU_IOCTL_PMU_GET_GPU_LOAD
  if (R_FAILED(rc)) {
    REXLOG_WARN("[xmow clock] GPU load measure: NONE (PMU_GET_GPU_LOAD 0x{:X}): GPU BOOST follows the frame rate",
                unsigned(rc));
    nvClose(g_nv_fd);
    nvExit();
    g_medida_gpu = -1;
    return -1.0;
  }
  static bool dicho = false;
  if (!dicho) {
    dicho = true;
    REXLOG_WARN("[xmow clock] GPU load measure: driver counter OK ({:.1f}%)", carga / 10.0);
  }
  return std::min(100.0, carga / 10.0);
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
      REXLOG_WARN("[xmow clock] xmow_gpu_boost_teto {} is not an allowed value (0 / 614 / 768): using {}", pedido, mejor);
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

// 1.0.2: the CPU rate alone (one clkrst session instead of two: the 0.05 s check while the CPU boost is on).
uint32_t LeerSoloCpu() {
  if (R_FAILED(clkrstInitialize())) return 0;
  u32 hz = 0;
  ClkrstSession sesion{};
  if (R_SUCCEEDED(clkrstOpenSession(&sesion, PcvModuleId_CpuBus, 3))) {
    if (R_FAILED(clkrstGetClockRate(&sesion, &hz))) hz = 0;
    clkrstCloseSession(&sesion);
  }
  clkrstExit();
  return hz;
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

// Clocks read at most once per tick, only when a path needs them.
struct Lecturas {
  bool hecho = false, cpu_hecho = false;
  uint32_t cpu = 0, gpu = 0;
  void Leer() {  // both (2 sessions)
    if (hecho) return;
    hecho = cpu_hecho = true;
    LeerRelojes(&cpu, &gpu);
  }
  void LeerCpu() {  // 1.0.2: the CPU only (1 session)
    if (cpu_hecho) return;
    cpu_hecho = true;
    cpu = LeerSoloCpu();
  }
};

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

// The CPU part of a tick. Holds g_cerrojo. 1.0.2: `carga` = the busiest core's load over `dt`, -2 = no new reading this
// tick, -1 = no measure (frame-rate fallback).
void TickCpu(int quer, int64_t ahora, int64_t dt, bool hueco, Lecturas& lec, double carga) {
  if (quer != g.ultimo_quer) {
    g.ultimo_quer = quer;
    g.pausado = false;  // the pause ends only when the cvar changes
    g_pausado_pub.store(false);
    g.otros.clear();
    g.todos.clear();
    g.carga.Reiniciar();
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
    return;
  }
  if (g.pausado) return;

  const bool medida = carga > -1.5;
  if (hueco) {
    g.carga.Reiniciar();
  } else if (carga >= 0.0) {
    g.carga.Sumar(carga, dt);
    g.minuto.Sumar(carga, dt);
  }

  if (!g.boost) {
    // IDLE -> BOOST: 1 s saturated at the base clock (or, with no measure, the old frame-rate need).
    double media = -1.0;
    if (medida) {
      if (g.carga.t < kVentanaInicioNs) return;
      media = g.carga.Media();
      g.carga.Reiniciar();
      const int64_t bajo = g_bajo_desde.load(std::memory_order_relaxed);
      if (media < kCargaCpuPct && (bajo == 0 || ahora - bajo < kVentanaInicioNs)) return;
    } else {
      const int64_t desde = g_necesita_desde.load(std::memory_order_relaxed);
      if (desde == 0 || ahora - desde < kNecesidadNs) return;
    }
    lec.LeerCpu();
    const uint32_t cpu = lec.cpu;
    // 0.1.35d: on top of the current rate, whoever set it; nothing to do at or above the ceiling.
    if (cpu == 0 || cpu + kToleranciaHz >= uint32_t(quer) * 1000000u) return;
    g.boost = true;
    g.boost_desde_ns = ahora;
    g.ultima_necesidad_ns = ahora;
    g.sujeto = true;
    g.orig_hz = cpu;
    g.puesto_mhz = 0;
    g.carga.Reiniciar();
    g_activo_pub.store(true);
    if (media >= 0.0) {
      REXLOG_WARN("[xmow clock] CPU boost on (busiest core {:.1f}% at {} MHz for 1 s) -> {} MHz", media, cpu / 1000000u, quer);
    } else {
      REXLOG_WARN("[xmow clock] CPU boost on (no load measure; avg {:.1f} ms) -> {} MHz (base {} MHz)",
                  g_media_ms.load(std::memory_order_relaxed), quer, cpu / 1000000u);
    }
  } else {
    // BOOST: checked every 3 s. The load at the ceiling scaled to the base clock still saturated = stay.
    bool fin = false;
    double media = -1.0, eq = -1.0;
    if (medida) {
      if (g.carga.t >= kRevisionNs) {
        media = g.carga.Media();
        g.carga.Reiniciar();
        const double base_mhz = double(g.orig_hz) / 1e6;
        eq = base_mhz > 0.0 ? media * double(quer) / base_mhz : 0.0;
        fin = eq < kCargaCpuPct && !g_muy_bajo.load(std::memory_order_relaxed);
      }
    } else {
      if (g_necesita_desde.load(std::memory_order_relaxed) != 0) g.ultima_necesidad_ns = ahora;
      fin = ahora - g.boost_desde_ns >= kBoostMinNs && ahora - g.ultima_necesidad_ns >= kSinNecesidadNs;
    }
    if (fin) {
      const bool ok = g.orig_hz != 0 ? FijarCpu(g.orig_hz) : true;
      if (media >= 0.0) {
        REXLOG_WARN("[xmow clock] CPU boost off after {:.1f} s (busiest core {:.1f}% at {} MHz = {:.0f}% at {} MHz) -> {} "
                    "MHz{}",
                    double(ahora - g.boost_desde_ns) / 1e9, media, quer, eq, g.orig_hz / 1000000u, g.orig_hz / 1000000u,
                    ok ? "" : ", REFUSED");
      } else {
        REXLOG_WARN("[xmow clock] CPU boost off after {:.1f} s (CPU -> {} MHz{})", double(ahora - g.boost_desde_ns) / 1e9,
                    g.orig_hz / 1000000u, ok ? "" : ", REFUSED");
      }
      g.boost = false;
      g.sujeto = false;
      g.puesto_mhz = 0;
      g.carga.Reiniciar();
      g_activo_pub.store(false);
      return;
    }
    lec.LeerCpu();
  }

  const bool dock = rex::ui::switch_saltynx::EnBaseEfectiva();
  const bool cambio_dock = g.dock_conocido && dock != g.dock;
  g.dock_conocido = true;
  g.dock = dock;
  const uint32_t cpu = lec.cpu;
  if (cpu == 0) return;  // no read: nothing to compare

  const uint32_t quer_hz = uint32_t(quer) * 1000000u;
  const char* razon = nullptr;
  if (g.puesto_mhz == 0) {
    razon = "boost";  // just entered BOOST (logged by the boost on line)
  } else if (g.puesto_mhz != quer) {
    razon = "menu";
  } else if (!Cerca(cpu, quer_hz)) {
    // The rate moved away from what we set. Back to the base (the original one) or right after a dock change or a resume
    // from sleep = the system reset it: set it again. Any other value = another tool.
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
    razon = cambio_dock ? "docked change" : hueco ? "resumed" : sistema ? "reset to the base rate" : "changed by another tool";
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

// The GPU part of a tick. Holds g_cerrojo. 1.0.2: `carga` = the GPU load over this tick, -1 = no measure.
void TickGpu(int quer, int64_t ahora, int64_t dt, bool hueco, Lecturas& lec, double carga) {
  if (quer != gg.ultimo_quer) {
    gg.ultimo_quer = quer;
    gg.pausado = false;  // the pause ends only when the cvar changes
    g_gpu_pausado_pub.store(false);
    gg.otros.clear();
    gg.todos.clear();
    gg.carga.Reiniciar();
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
  const bool medida = carga >= 0.0;
  if (hueco) {
    gg.carga.Reiniciar();
  } else if (medida) {
    gg.carga.Sumar(carga, dt);
    gg.minuto.Sumar(carga, dt);
  }

  if (!gg.boost) {
    double media = -1.0;
    if (medida) {
      if (gg.carga.t < kVentanaInicioNs) return;
      media = gg.carga.Media();
      gg.carga.Reiniciar();
      const int64_t bajo = g_bajo_desde.load(std::memory_order_relaxed);
      if (media < kCargaGpuPct && (bajo == 0 || ahora - bajo < kVentanaInicioNs)) return;
    } else {
      const int64_t desde = g_necesita_desde.load(std::memory_order_relaxed);
      if (desde == 0 || ahora - desde < kNecesidadNs) return;
    }
    lec.Leer();
    if (lec.gpu == 0 || lec.gpu + kToleranciaHz >= quer_hz) return;  // nothing to do at or above the ceiling
    if (lec.gpu < kGpuPisoHz) return;  // a temporary system rate: wait for the real base
    gg.base_hz = lec.gpu;
    g_gpu_mhz.store(lec.gpu / 1000000u);  // the base, for the AUTO resolution
    gg.boost = true;
    gg.boost_desde_ns = ahora;
    gg.ultima_necesidad_ns = ahora;
    gg.ultima_lectura_ns = ahora;
    gg.carga.Reiniciar();
    gg.otros.clear();
    gg.todos.clear();
    gg.dock = rex::ui::switch_saltynx::EnBaseEfectiva();
    gg.dock_conocido = true;
    const bool ok = FijarGpu(quer_hz);
    gg.puesto_mhz = quer;
    g_gpu_activo_pub.store(true);
    if (media >= 0.0) {
      REXLOG_WARN("[xmow clock] GPU boost on (load {:.1f}% at {} MHz for 1 s) -> {} MHz{}", media, gg.base_hz / 1000000u, quer,
                  ok ? "" : " (clkrst REFUSED)");
    } else {
      REXLOG_WARN("[xmow clock] GPU boost on (no load measure; avg {:.1f} ms) -> GPU {} MHz (base {} MHz){}",
                  g_media_ms.load(std::memory_order_relaxed), quer, gg.base_hz / 1000000u, ok ? "" : " (clkrst REFUSED)");
    }
    return;
  }

  // BOOST
  const bool dock = rex::ui::switch_saltynx::EnBaseEfectiva();
  if (gg.dock_conocido && dock != gg.dock) {
    // Docked <-> handheld: the system sets its own GPU rate; the base is no longer valid. End without writing anything.
    gg.dock = dock;
    gg.boost = false;
    gg.carga.Reiniciar();
    g_gpu_activo_pub.store(false);
    REXLOG_WARN("[xmow clock] GPU boost off (dock change after {:.1f} s)", double(ahora - gg.boost_desde_ns) / 1e9);
    return;
  }
  bool fin = false;
  double media = -1.0, eq = -1.0;
  if (medida) {
    if (gg.carga.t >= kRevisionNs) {
      media = gg.carga.Media();
      gg.carga.Reiniciar();
      const double base_mhz = double(gg.base_hz) / 1e6;
      eq = base_mhz > 0.0 ? media * double(quer) / base_mhz : 0.0;
      fin = eq < kCargaGpuPct && !g_muy_bajo.load(std::memory_order_relaxed);
    }
  } else {
    if (g_necesita_desde.load(std::memory_order_relaxed) != 0) gg.ultima_necesidad_ns = ahora;
    fin = ahora - gg.boost_desde_ns >= kBoostMinNs && ahora - gg.ultima_necesidad_ns >= kSinNecesidadNs;
  }
  if (fin) {
    const bool ok = gg.base_hz != 0 ? FijarGpu(gg.base_hz) : true;
    if (media >= 0.0) {
      REXLOG_WARN("[xmow clock] GPU boost off after {:.1f} s (load {:.1f}% at {} MHz = {:.0f}% at {} MHz) -> {} MHz{}",
                  double(ahora - gg.boost_desde_ns) / 1e9, media, quer, eq, gg.base_hz / 1000000u, gg.base_hz / 1000000u,
                  ok ? "" : ", REFUSED");
    } else {
      REXLOG_WARN("[xmow clock] GPU boost off after {:.1f} s (GPU -> {} MHz{})", double(ahora - gg.boost_desde_ns) / 1e9,
                  gg.base_hz / 1000000u, ok ? "" : ", REFUSED");
    }
    gg.boost = false;
    gg.carga.Reiniciar();
    g_gpu_activo_pub.store(false);
    return;
  }
  if (ahora - gg.ultima_lectura_ns < kLecturaGpuNs && gg.puesto_mhz == quer) return;  // the GPU rate is read every 0.1 s
  gg.ultima_lectura_ns = ahora;
  lec.Leer();
  if (lec.gpu == 0) return;
  if (gg.puesto_mhz != quer) {  // the ceiling was changed in the menu while boosting
    if (gg.base_hz + kToleranciaHz >= quer_hz) {
      if (gg.base_hz != 0) FijarGpu(gg.base_hz);
      gg.boost = false;
      gg.carga.Reiniciar();
      g_gpu_activo_pub.store(false);
      return;
    }
    FijarGpu(quer_hz);
    gg.puesto_mhz = quer;
    return;
  }
  if (!Cerca(lec.gpu, quer_hz)) {
    // Back to the base = the system / a tool reset it: set it again at once. Any other value = another tool.
    const bool sistema = Cerca(lec.gpu, gg.base_hz) || hueco || lec.gpu < kGpuPisoHz;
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

  // 1.0.2: the loads are sampled every tick while their ceiling is on. A CPU reading covers every tick since the previous
  // one: its weight is all that time.
  const double carga_cpu = quer > 0 && !g.pausado ? CargaCpu(ahora) : -1.0;
  static int64_t cpu_dt_pendiente = 0;
  int64_t cpu_dt = 0;
  if (carga_cpu >= 0.0) {
    cpu_dt = cpu_dt_pendiente + dt_ns;
    cpu_dt_pendiente = 0;
  } else {
    cpu_dt_pendiente = carga_cpu > -1.5 && !hueco ? cpu_dt_pendiente + dt_ns : 0;
  }
  const double carga_gpu = quer_gpu > 0 && !gg.pausado ? CargaGpu() : -1.0;
  if (g.boost) g.boost_acum_ns += dt_ns;
  if (gg.boost) gg.boost_acum_ns += dt_ns;

  Lecturas lec;
  // The AUTO resolution needs the GPU's BASE rate (never a boosted one): read both clocks while it is on.
  if (automatico && !gg.boost) {
    lec.Leer();
    if (lec.gpu != 0) g_gpu_mhz.store(lec.gpu / 1000000u);
  }
  TickCpu(quer, ahora, cpu_dt, hueco, lec, carga_cpu);
  TickGpu(quer_gpu, ahora, dt_ns, hueco, lec, carga_gpu);

  if (!automatico && quer == 0 && quer_gpu == 0) g_gpu_mhz.store(0);

  // 60 s counters of both boosts and loads.
  if (quer == 0 && quer_gpu == 0) {
    g.ventana_ini_ns = 0;
    g.boost_acum_ns = 0;
    gg.boost_acum_ns = 0;
    g.minuto.Reiniciar();
    gg.minuto.Reiniciar();
  } else {
    if (g.ventana_ini_ns == 0) {
      g.ventana_ini_ns = ahora;
      g.resets_ini = g_resets.load();
    }
    if (ahora - g.ventana_ini_ns >= kResumenNs) {
      const double lapso = double(ahora - g.ventana_ini_ns);
      REXLOG_WARN("[xmow clock] CPU boost {:.0f} %, GPU boost {:.0f} % of the time; load busiest core {:.0f} %, GPU {:.0f} %; "
                  "{} re-sets",
                  100.0 * double(g.boost_acum_ns) / lapso, 100.0 * double(gg.boost_acum_ns) / lapso, g.minuto.Media(),
                  gg.minuto.Media(), g_resets.load() - g.resets_ini);
      g.ventana_ini_ns = ahora;
      g.resets_ini = g_resets.load();
      g.boost_acum_ns = 0;
      gg.boost_acum_ns = 0;
      g.minuto.Reiniciar();
      gg.minuto.Reiniciar();
    }
  }
}

void* Hilo(void*) {
  IniciarMuestreadores();
  while (!g_salir.load()) {
    Tick();
    const bool activo = (REXCVAR_GET(xmow_cpu_mhz) > 0 && !g_pausado_pub.load(std::memory_order_relaxed)) ||
                        (REXCVAR_GET(xmow_gpu_boost_teto) > 0 && !g_gpu_pausado_pub.load(std::memory_order_relaxed));
    svcSleepThread(Activo()      ? uint64_t(kTickCpuBoostNs)
                   : GpuActivo() ? uint64_t(kTickBoostNs)
                   : activo      ? uint64_t(kTickActivoNs)
                                 : 1000000000ULL);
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
    if (g_bajo_desde.load(std::memory_order_relaxed) != 0) g_bajo_desde.store(0, std::memory_order_relaxed);
    g_muy_bajo.store(false, std::memory_order_relaxed);
    g_media_ms.store(0.0f, std::memory_order_relaxed);
    return;
  }
  if (!(ms_frame > 0.0f)) return;
  if (ms_frame > kMaxMuestraMs) ms_frame = kMaxMuestraMs;
  const float previa = g_media_ms.load(std::memory_order_relaxed);
  const float media = previa <= 0.0f ? ms_frame : previa + kAlfa * (ms_frame - previa);
  g_media_ms.store(media, std::memory_order_relaxed);
  g_main_ms.store(ms_cpu_main, std::memory_order_relaxed);
  if (media > kBajoMs) {
    if (g_bajo_desde.load(std::memory_order_relaxed) == 0) g_bajo_desde.store(AhoraNs(), std::memory_order_relaxed);
  } else if (g_bajo_desde.load(std::memory_order_relaxed) != 0) {
    g_bajo_desde.store(0, std::memory_order_relaxed);
  }
  g_muy_bajo.store(media > kMuyBajoMs, std::memory_order_relaxed);
  if (media > kLimiteMs) {
    if (g_necesita_desde.load(std::memory_order_relaxed) == 0) g_necesita_desde.store(AhoraNs(), std::memory_order_relaxed);
  } else if (g_necesita_desde.load(std::memory_order_relaxed) != 0) {
    g_necesita_desde.store(0, std::memory_order_relaxed);
  }
}

}  // namespace xmow::cpu_clock
