// XMOW 0.1.34g - CPU EXPERIMENTS on the game's main thread (test 43 live stack profile, ESTADO_XMOW "frente 3": in bad
// fights the main thread is the limit; particles ~24 %, the GFx HUD ~15 %, memcpy/memset ~2.4 % of its active time).
// Four options (0.1.34h: + particles off-screen skip; HUD half rate made to work with the 0.0333 s clamp), all off by default, live, in the advanced menu (CPU EXPERIMENTS) and saved to xmow.toml. Each one
// prints a "[xmow cpu34g]" line with the report of xmow_cpu33.cpp (every 10 s, diagnostics on) when on or when it has
// counted something. Read from the recompiled code (out/codegen/generated/default):
//
//   sub_82847F58  UParticleSystemComponent::Tick(this r3, DeltaTime f1) (xmow_recomp.177.cpp; vtable slot +296, no
//                 direct caller). It scales f1 by Owner+140, this+492 and Template(+448)+72, adds it to AccumTickTime
//                 (+548), ticks every emitter instance (EmitterInstances Data +452 / Num +456, vtable +28 and +140 with
//                 that f1), updates bounds, PartSysVelocity = (Location - OldPosition) / DeltaTime (+520, +508) and at
//                 the end adds itself to GParticleDataManager (sub_828F1C48 on 0x83545544), whose per frame pass
//                 (sub_828E19B8 -> vtable +620 sub_82847AA8) builds the dynamic data the render thread draws. With
//                 Template+60 == 1 (fixed time update mode) it uses Template+68 instead of f1. The normal per frame call
//                 is AActor's component loop sub_828016A8 (vtable +296 with lr = 0x8280183C); ActivateSystem's warm up
//                 and anything else call it with another return address.
//   xmow_particulas_meia_taxa: on a gameplay map, a component the normal loop ticked on the previous frame, in the
//   same state (flags +488, AccumTickTime +548, Template +448, EmitterInstances +452/+456 as that tick left them),
//   variable time, DeltaTime > 0, skips every other frame (half of the components on even frames, half on odd ones:
//   a hash of the address); the next tick gets the skipped DeltaTime added. A skipped component is not added to
//   GParticleDataManager that frame, so its render data stays the last one (its particles did not move). Any state
//   change since our last tick (activation, reset, deactivation, warm up, instances rebuilt), a gap of frames, another
//   caller, another thread or a frontend map: the tick runs at once with its own DeltaTime. Chosen over skipping
//   components not rendered recently: UE3 already does that per template (SecondsBeforeInactive vs LastRenderTime
//   +432, at the start of this Tick), and the fights are where the particles are seen.
//
//   xmow_particulas_fora_de_vista (0.1.34h): the same eligible component (normal loop, same state as our last tick,
//   variable time, gameplay, DeltaTime > 0) tracked for at least 15 frames in a row, whose LastRenderTime (+432, the
//   float this Tick compares with WorldInfo +864 plus SecondsBeforeInactive before it deactivates a system) is more than
//   0.5 s of world time old, ticks only every 4th frame with the skipped time added (never more than 0.25 s carried:
//   past that it ticks at once). A new / restarted / reset component is tracked from 0 again, so its first frames always
//   tick. The render thread keeps writing LastRenderTime while the proxy is drawn, so a system seen again ticks every
//   frame from the next one (its bounds were updated at most 3 frames before).
//
//   sub_822AF4A8  FGFxEngine::Tick (xmow_recomp.234.cpp; reached from the viewport's interaction loop sub_825CEBE8 via
//                 the tail call in sub_822B20E0, i.e. the 829886C8 -> 825CEBE8 -> 822AF4A8 -> 82E0FF48 stack of the
//                 profile). It ignores its f1: for each movie of GGFxEngine (0x835D0354; lists Data +20 / Num +24 and
//                 Data +44 / Num +48) delta = WorldInfo time (+864, or +868 when movie+76 == 1, real time) - movie+56,
//                 movie+56 = now, the first list's delta clamped to the float at 0x82086AFC, then
//                 movie+52->Advance(delta, 2) (vtable +120) when movie+68 is set.
//   xmow_hud_meia_taxa: on a gameplay map, while the world time (+864) moves (not paused) and no open movie uses real
//   time (the pause and front end menus do), every other FGFxEngine::Tick is skipped. The next one advances each movie
//   by the whole time since its last advance (the engine's own movie+56), so nothing is lost; health and rage values
//   the script sets in between show at that advance.
//   0.1.34h (test 46: the option never ran, the clamp at 0x82086AFC is 0.0333 s): the clamp (f31, read once per call
//   from that float, only when list 1 is not empty) applies to list 1 only; list 2 has none. So the tick after a skipped
//   one is done here, the same code as the original (same frame of 144 bytes, same back chain, same r3 / r5 = 2 / f1
//   and return addresses 0x822AF560 / 0x822AF5D8 into each movie+52's vtable +120, r4 left as it is), except that a
//   list 1 movie last advanced before the skipped call gets min(skip - last, clamp) + min(now - skip, clamp): exactly
//   what the two calls would have advanced. The guest constant is never written (other code may read it).
//
//   sub_82C2A290  the C runtime memcpy (xmow_recomp.226.cpp): r3 dst, r4 src, r5 bytes (32-bit compares), forward
//                 copies only (bytes to 8-align dst, then 8 / 4 / 1-byte or 128-byte blocks by the source alignment),
//                 no overlap handling, r3 restored at the end (the dst). sub_82C2A1F0 the memset (xmow_recomp.48.cpp):
//                 r3 dst, r4 byte (only its low 8 bits are stored), r5 bytes, r3 kept.
//   xmow_memcpy_nativo: host memcpy / memset on base + address for n < 2 GB without overlap (memcpy) and without
//   crossing the 4 GB window or the PC build's physical window offset; anything else runs the guest code. r3 is the
//   same; the guest's red zone store (r1 - 8) and its scratch registers (r0, r4-r12, volatile in the ABI) are not
//   reproduced. Before the first native call a self-check runs both guest functions and the native ones on the same
//   guest buffers (every alignment, 0-1000 bytes); any difference turns the option off for this boot (logged).
//
// Hooked through the weak alias (REX_HOOK_RAW). The particle tick and the GFx tick have no same-file caller; the few
// same-file calls of memcpy / memset may be inlined by the codegen and keep the guest code (exact either way).

#include "xmow_pch.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <iterator>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "xmow_cpu33.h"

REXCVAR_DECLARE(bool, xmow_amostragem_pilas);  // gow2_gpu.cpp
REXCVAR_DEFINE_BOOL(xmow_particulas_meia_taxa, false, "XMOW",
                    "EXPERIMENTAL. Gameplay maps: each particle system component ticks every other frame with the "
                    "skipped DeltaTime added (never its first tick after a state change, never paused, never fixed "
                    "time systems). Off = as 0.1.34f. Live");
REXCVAR_DEFINE_BOOL(xmow_particulas_fora_de_vista, false, "XMOW",
                    "EXPERIMENTAL. Gameplay maps: a particle system component not rendered for 0.5 s of world time "
                    "ticks every 4th frame with the skipped DeltaTime added (at most 0.25 s carried; never in its first "
                    "15 frames after a state change, never paused, never fixed time systems). Off = as 0.1.34g. Live");
REXCVAR_DEFINE_BOOL(xmow_hud_meia_taxa, false, "XMOW",
                    "EXPERIMENTAL. Gameplay maps, not paused, no real time movie open: the GFx engine tick (the HUD's "
                    "Advance) runs every other frame with the whole elapsed time. Off = as 0.1.34f. Live");
REXCVAR_DEFINE_BOOL(xmow_memcpy_nativo, false, "XMOW",
                    "EXPERIMENTAL. The game's memcpy (sub_82C2A290) and memset (sub_82C2A1F0) as host code (same bytes; "
                    "overlapping copies stay guest). A self-check against the guest code runs first and turns it off "
                    "on any difference. Off = as 0.1.34f. Live");

bool XmowMapaDeJogo();  // src/xmow_resolucao_interna.cpp: the last map loaded is a gameplay map ("<map>_p")

namespace xmow::cpu34g {
namespace {
using xmow::cpu33::Contador;

constexpr uint32_t kGWorld = 0x835E8C9C;      // lis -31905 / lwz -29540
constexpr uint32_t kGGFxEngine = 0x835D0354;  // lis -31907 / lwz 852
constexpr uint32_t kClampGfx = 0x82086AFC;    // lis -32248 / addi 25536 / lfs 1852
constexpr uint32_t kLrTickComponentes = 0x8280183C;

// WorldInfo (GWorld -> +80 -> +60 -> [0]) time bits at +864, as the particle and GFx ticks read it. 0 = no world.
uint32_t TiempoMundo(uint8_t* base) {
  const uint32_t w = REX_LOAD_U32(kGWorld);
  if (!w) return 0;
  const uint32_t nivel = REX_LOAD_U32(w + 80);
  if (!nivel) return 0;
  const uint32_t actores = REX_LOAD_U32(nivel + 60);
  if (!actores) return 0;
  const uint32_t info = REX_LOAD_U32(actores);
  return info ? REX_LOAD_U32(info + 864) : 0;
}
float ComoFloat(uint32_t bits) {
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}

// ---- 1. Particles ----
struct Estado {
  uint32_t quadro = 0;  // last frame the normal loop called it
  bool corrio = false;  // that call ran the tick (false: skipped)
  float pendiente = 0;  // DeltaTime skipped, added to the next tick
  uint32_t flags = 0, acum = 0, plantilla = 0, datos = 0, num = 0;  // as our last tick left them
  uint16_t seguidos = 0;  // 0.1.34h: frames tracked in a row in the same state (0 after new / gap / state change)
  uint8_t saltos = 0;     // 0.1.34h: skips in a row since the last tick
};
// 0.1.34h xmow_particulas_fora_de_vista
constexpr float kFueraDeVistaS = 0.5f;      // world seconds since LastRenderTime (+432)
constexpr uint8_t kFueraCada = 4;           // ticks every 4th frame while off-screen
constexpr float kFueraMaxPendiente = 0.25f; // never more DeltaTime carried than this
constexpr uint16_t kFueraMinSeguidos = 15;  // frames in the same state before it may be skipped
std::unordered_map<uint32_t, Estado> g_estados;  // game thread only
std::thread::id g_hilo_juego;
uint32_t g_quadro = 0, g_tiempo_visto = 0;
bool g_part_antes = false;
Contador g_p_llamadas, g_p_saltadas, g_p_acumuladas, g_p_nuevas, g_p_cambio, g_p_fijo, g_p_fuera, g_p_otro;
Contador g_p_fv_fuera, g_p_fv_saltadas;  // 0.1.34h: eligible ticks of components off-screen, and how many were skipped
std::atomic<uint32_t> g_p_bits{0};  // flag bits that differed when a state change forced a tick
std::atomic<uint32_t> g_p_rastreados{0};  // g_estados.size(), for the report thread

void LeerFirma(uint8_t* base, uint32_t c, Estado& e) {
  e.flags = REX_LOAD_U32(c + 488);
  e.acum = REX_LOAD_U32(c + 548);
  e.plantilla = REX_LOAD_U32(c + 448);
  e.datos = REX_LOAD_U32(c + 452);
  e.num = REX_LOAD_U32(c + 456);
}

// ---- 2. HUD ----
bool g_hud_saltado = false;
uint32_t g_hud_tiempo = 0;
float g_hud_salto_juego = 0, g_hud_salto_real = 0;  // 0.1.34h: WorldInfo +864 / +868 when the last tick was skipped
Contador g_h_llamadas, g_h_saltadas, g_h_menu, g_h_pausa, g_h_fuera;
Contador g_h_dobles, g_h_recuperadas;  // 0.1.34h: ticks done here with the two frames' time; list 1 deltas one clamp would cut
std::atomic<bool> g_h_clamp_visto{false};
std::atomic<uint32_t> g_h_clamp_bits{0};  // the clamp read at the first tick, for the report

uint32_t ComoBits(float f) {
  uint32_t b;
  std::memcpy(&b, &f, 4);
  return b;
}

// 0.1.34h: FGFxEngine::Tick as the original (xmow_recomp.234.cpp sub_822AF4A8), for the tick right after a skipped
// one: a list 1 movie last advanced before the skipped call gets what the two calls would have given it, each clamped.
// false (nothing done) without a world, as the original would read through null pointers.
bool TickGfxDosQuadros(PPCContext& ctx, uint8_t* base, uint32_t motor) {
  const uint32_t w = REX_LOAD_U32(kGWorld);
  const uint32_t nivel = w ? REX_LOAD_U32(w + 80) : 0;
  const uint32_t actores = nivel ? REX_LOAD_U32(nivel + 60) : 0;
  const uint32_t info = actores ? REX_LOAD_U32(actores) : 0;
  if (!info) return false;
  ctx.fpscr.disableFlushMode();
  const float ahora_juego = ComoFloat(REX_LOAD_U32(info + 864));  // lfs f30,864(r6)
  const float ahora_real = ComoFloat(REX_LOAD_U32(info + 868));   // lfs f29,868(r6)
  const PPCRegister r1 = ctx.r1;
  const uint64_t lr = ctx.lr;
  const uint32_t marco = r1.u32 - 144;  // stwu r1,-144(r1)
  REX_STORE_U32(marco, r1.u32);
  ctx.r1.u64 = marco;
  if (int32_t(REX_LOAD_U32(motor + 24)) > 0) {
    const float tope = ComoFloat(REX_LOAD_U32(kClampGfx));  // lfs f31,1852(r10): once, before the loop
    for (int32_t i = 0; i < int32_t(REX_LOAD_U32(motor + 24)); ++i) {  // Num re-read every pass, as the original
      const uint32_t m = REX_LOAD_U32(REX_LOAD_U32(motor + 20) + 4u * uint32_t(i));
      const bool real = int32_t(REX_LOAD_U32(m + 76)) == 1;
      const float ahora = real ? ahora_real : ahora_juego;
      const float antes = ComoFloat(REX_LOAD_U32(m + 56));
      float d = ahora - antes;  // fsubs f1,f0,f13
      REX_STORE_U32(m + 56, ComoBits(ahora));
      const float salto = real ? g_hud_salto_real : g_hud_salto_juego;
      if (antes <= salto && salto <= ahora) {  // the skipped call would have advanced it to `salto` first
        float d1 = salto - antes, d2 = ahora - salto;
        if (d1 > tope) d1 = tope;
        if (d2 > tope) d2 = tope;
        if (d > tope && d1 + d2 > tope) g_h_recuperadas.Sumar();
        d = d1 + d2;
      } else if (d > tope) {  // fcmpu f1,f31 / ble / fmr f1,f31 (a NaN stays)
        d = tope;
      }
      if (REX_LOAD_U32(m + 68)) {
        const uint32_t obj = REX_LOAD_U32(m + 52);
        ctx.r3.u64 = obj;
        ctx.r5.u64 = 2;
        ctx.f1.f64 = double(d);
        ctx.lr = 0x822AF560;
        REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(obj) + 120));
      }
    }
  }
  for (int32_t i = 0; i < int32_t(REX_LOAD_U32(motor + 48)); ++i) {  // list 2: no clamp
    const uint32_t m = REX_LOAD_U32(REX_LOAD_U32(motor + 44) + 4u * uint32_t(i));
    const float ahora = int32_t(REX_LOAD_U32(m + 76)) == 1 ? ahora_real : ahora_juego;
    const uint32_t activa = REX_LOAD_U32(m + 68);
    const float antes = ComoFloat(REX_LOAD_U32(m + 56));
    REX_STORE_U32(m + 56, ComoBits(ahora));
    const float d = ahora - antes;
    if (activa) {
      const uint32_t obj = REX_LOAD_U32(m + 52);
      ctx.r3.u64 = obj;
      ctx.r5.u64 = 2;
      ctx.f1.f64 = double(d);
      ctx.lr = 0x822AF5D8;
      REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(obj) + 120));
    }
  }
  ctx.r1 = r1;
  ctx.lr = lr;
  return true;
}

// 1 when no open movie of GGFxEngine uses real time (movie+76 == 1) and the lists are sane.
bool PeliculasDeJuego(uint8_t* base, uint32_t motor) {
  for (uint32_t lista : {20u, 44u}) {
    const uint32_t datos = REX_LOAD_U32(motor + lista);
    const int32_t num = int32_t(REX_LOAD_U32(motor + lista + 4));
    if (num < 0 || num > 64 || (num && !datos)) return false;
    for (int32_t i = 0; i < num; ++i) {
      const uint32_t m = REX_LOAD_U32(datos + 4 * uint32_t(i));
      if (m && REX_LOAD_U32(m + 76) == 1) return false;
    }
  }
  return true;
}

// ---- 2b. HUD: which movies use real time (0.1.34i, test 47: the HUD half rate gate "real time movie open" held for the
// whole gameplay). Read only, nothing changed: every 10 s on a gameplay map one "[xmow hud movies]" line with each
// movie of both lists (pointer, movie+76 timing mode, movie+68 update flag, movie+52 view and its vtable), and once per
// movie a "[xmow hud movie]" line with what can be read around it: its first 32 words, the vtable of each object they
// point to (the class, to look up offline), and any text found (UE3 FString {Data UTF-16BE, Num, Max}, a C string, a
// GFx GString (DataDesc: size, refcount, chars at +8) or UTF-16 text), also one level into those objects.
// The first and the last byte of a guest range are in readable pages (as xmow_resolucao_interna.cpp GuestLegible).
bool GuestLegible(uint32_t direccion, uint32_t bytes) {
  if (direccion == 0 || bytes == 0 || bytes > 4096 || uint64_t(direccion) + bytes > 0x100000000ull) return false;
  rex::memory::Memory* memoria = rex::system::kernel_memory();
  if (!memoria) return false;
  auto legible = [&](uint32_t d) {
    rex::memory::BaseHeap* heap = memoria->LookupHeap(d);
    uint32_t proteccion = 0;
    return heap && heap->QueryProtect(d, &proteccion) && (proteccion & rex::memory::kMemoryProtectRead);
  };
  return legible(direccion) && legible(direccion + bytes - 1);
}
inline bool EsVtable(uint32_t v) { return v >= 0x82000000u && v < 0x84000000u; }  // the XEX image
// Text at p: a C string (4-63 printable bytes and a 0) or UTF-16BE (3-63 printable characters and a 0); empty if none.
std::string TextoEn(uint8_t* base, uint32_t p) {
  if ((p & 1u) || !GuestLegible(p, 128)) return {};
  std::string s;
  for (uint32_t i = 0; i < 64; ++i) {
    const uint8_t c = REX_LOAD_U8(p + i);
    if (c == 0) {
      if (s.size() >= 4) return "\"" + s + "\"";
      break;
    }
    if (c < 0x20 || c >= 0x7F) break;
    s += char(c);
  }
  s.clear();
  for (uint32_t i = 0; i < 64; ++i) {
    const uint16_t c = REX_LOAD_U16(p + 2 * i);
    if (c == 0) {
      if (s.size() >= 3) return "L\"" + s + "\"";
      break;
    }
    if (c < 0x20 || c >= 0x7F) break;
    s += char(c);
  }
  return {};
}
// Texts in the 32 words at o (FStrings, then pointers to text, GString data +8); at most `max` of them.
std::string TextosDe(uint8_t* base, uint32_t o, int max) {
  std::string r;
  if (!GuestLegible(o, 128)) return r;
  int n = 0;
  for (uint32_t i = 0; i < 32 && n < max; ++i) {
    const uint32_t w = REX_LOAD_U32(o + 4 * i);
    if (!w || (w & 3u)) continue;
    std::string t;
    if (i + 2 < 32) {
      const int32_t num = int32_t(REX_LOAD_U32(o + 4 * i + 4)), cap = int32_t(REX_LOAD_U32(o + 4 * i + 8));
      if (num > 0 && num <= 260 && cap >= num && cap <= 4096) t = TextoEn(base, w);
      if (!t.empty()) t = "FString " + t;
    }
    if (t.empty()) t = TextoEn(base, w);
    if (t.empty()) {
      const std::string g = TextoEn(base, w + 8);
      if (!g.empty()) t = "GString " + g;
    }
    if (!t.empty()) {
      r += fmt::format(" +{}:{}", 4 * i, t);
      ++n;
    }
  }
  return r;
}
void DescribirPelicula(uint8_t* base, uint32_t m, uint32_t lista, int i) {
  if (!GuestLegible(m, 128)) {
    REXLOG_INFO("[xmow hud movie] list {} #{} {:08X}: not readable", lista, i, m);
    return;
  }
  std::string palabras, objetos;
  for (uint32_t k = 0; k < 32; ++k) {
    const uint32_t w = REX_LOAD_U32(m + 4 * k);
    palabras += fmt::format("{}{:08X}", k ? " " : "", w);
    if (w && !(w & 3u) && !EsVtable(w) && GuestLegible(w, 4) && EsVtable(REX_LOAD_U32(w))) {
      objetos += fmt::format(" +{}->{:08X} vt {:08X}{}", 4 * k, w, REX_LOAD_U32(w), TextosDe(base, w, 2));
    }
  }
  REXLOG_INFO("[xmow hud movie] list {} #{} {:08X} (vt {:08X}, +76 timing {}, +68 update {}): words {}; objects:{}; "
              "texts:{}",
              lista, i, m, EsVtable(REX_LOAD_U32(m)) ? REX_LOAD_U32(m) : 0, int32_t(REX_LOAD_U32(m + 76)),
              REX_LOAD_U32(m + 68), palabras, objetos.empty() ? " -" : objetos,
              [&] { const std::string t = TextosDe(base, m, 6); return t.empty() ? std::string(" -") : t; }());
}
std::chrono::steady_clock::time_point g_hud_log_ultimo{};
std::vector<uint32_t> g_hud_descritas;  // movies already described (game thread only), at most 64
void LogPeliculas(uint8_t* base) {
  const auto ahora = std::chrono::steady_clock::now();
  if (ahora - g_hud_log_ultimo < std::chrono::seconds(10) || !XmowMapaDeJogo()) return;
  g_hud_log_ultimo = ahora;
  const uint32_t motor = REX_LOAD_U32(kGGFxEngine);
  if (!motor || !GuestLegible(motor, 52)) {
    REXLOG_INFO("[xmow hud movies] no GFx engine (0x835D0354 = {:08X})", motor);
    return;
  }
  std::string texto;
  int reales1 = 0, reales2 = 0;
  for (uint32_t lista : {20u, 44u}) {
    const uint32_t datos = REX_LOAD_U32(motor + lista);
    const int32_t num = int32_t(REX_LOAD_U32(motor + lista + 4));
    const uint32_t n_lista = lista == 20 ? 1 : 2;
    texto += fmt::format("{}list {} ({} movies):", n_lista == 1 ? "" : "; ", n_lista, num);
    if (num < 0 || num > 64 || (num && !GuestLegible(datos, uint32_t(num) * 4u))) {
      texto += " NOT SANE";
      continue;
    }
    for (int32_t i = 0; i < num; ++i) {
      const uint32_t m = REX_LOAD_U32(datos + 4 * uint32_t(i));
      if (!m || !GuestLegible(m, 80)) {
        texto += fmt::format(" [{:08X} not readable]", m);
        continue;
      }
      const int32_t modo = int32_t(REX_LOAD_U32(m + 76));
      const uint32_t vista = REX_LOAD_U32(m + 52);
      const uint32_t vt_vista = vista && GuestLegible(vista, 4) ? REX_LOAD_U32(vista) : 0;
      if (modo == 1) ++(n_lista == 1 ? reales1 : reales2);
      texto += fmt::format(" [{:08X} {} update {} view {:08X} vt {:08X}]", m, modo == 1 ? "REAL TIME" : "game time",
                           REX_LOAD_U32(m + 68), vista, vt_vista);
      if (std::find(g_hud_descritas.begin(), g_hud_descritas.end(), m) == g_hud_descritas.end() &&
          g_hud_descritas.size() < 64) {
        g_hud_descritas.push_back(m);
        DescribirPelicula(base, m, n_lista, i);
      }
    }
  }
  REXLOG_INFO("[xmow hud movies] {}; real time: {} in list 1, {} in list 2 (HUD HALF RATE runs only with none in "
              "either)", texto, reales1, reales2);
}

// ---- 3. memcpy / memset ----
// Per thread slots: the copies come from every thread at a high rate, so no shared counter line.
struct alignas(64) Ranura {
  uint64_t cpy = 0, cpy_bytes = 0, cpy_guest = 0, set = 0, set_bytes = 0, set_guest = 0;
};
constexpr int kRanuras = 16;
Ranura g_ranuras[kRanuras];
std::atomic<int> g_ranura_siguiente{0};
Ranura& MiRanura() {
  thread_local Ranura* r = &g_ranuras[g_ranura_siguiente.fetch_add(1, std::memory_order_relaxed) % kRanuras];
  return *r;
}
std::atomic<int> g_prueba{0};  // 0 not run, 1 running, 2 passed, 3 failed (off for this boot)

inline bool RangoHost(uint32_t d, uint32_t n) {
  if (uint64_t(d) + n > 0x100000000ull) return false;
  // Review 0.1.34g: never the physical views (0xA0000000+): GPU-watched pages fault there and the fault decoder only
  // emulates the guest's aligned accesses, not libc's unaligned/overlapping LDP/STP or DC ZVA.
  if (uint64_t(d) + n > 0xA0000000ull) return false;
  return REX_PHYS_HOST_OFFSET(d) == REX_PHYS_HOST_OFFSET(d + n - 1);
}
bool MemcpyNativo(PPCContext& ctx, uint8_t* base) {
  if (ctx.r5.u32 >> 31) return false;  // the guest uses only the low word of r5
  const uint32_t n = ctx.r5.u32, d = ctx.r3.u32, s = ctx.r4.u32;
  if (n == 0) return true;  // r3 kept, nothing written
  if (!RangoHost(d, n) || !RangoHost(s, n)) return false;
  if (uint64_t(d) < uint64_t(s) + n && uint64_t(s) < uint64_t(d) + n) return false;  // overlap: the guest's forward order decides
  std::memcpy(REX_RAW_ADDR(d), REX_RAW_ADDR(s), n);
  return true;
}
bool MemsetNativo(PPCContext& ctx, uint8_t* base) {
  if (ctx.r5.u32 >> 31) return false;  // the guest uses only the low word of r5
  const uint32_t n = ctx.r5.u32, d = ctx.r3.u32;
  if (n == 0) return true;
  if (!RangoHost(d, n)) return false;
  std::memset(REX_RAW_ADDR(d), ctx.r4.u8, n);
  return true;
}
}  // namespace
}  // namespace xmow::cpu34g

REX_EXTERN(__imp__sub_82C2A290);
REX_EXTERN(__imp__sub_82C2A1F0);

namespace xmow::cpu34g {
namespace {
// Guest vs native on one 8 KB guest buffer: src at +so, dst at +4096+do (memcpy), dst at +do (memset); the whole
// buffer and r3 must match. The guest functions run on a copy of the caller's context (same r1: the red zone). Every
// other case has garbage in the high word of r5 (both use only its low word).
inline uint64_t Alto(uint32_t semilla) { return (semilla & 1) ? 0xFFFFFFFF00000000ull : 0; }
bool AutoPrueba(PPCContext& ctx, uint8_t* base) {
  rex::memory::Memory* memoria = rex::system::kernel_memory();
  constexpr uint32_t kTam = 8192;
  const uint32_t buf = memoria ? memoria->SystemHeapAlloc(kTam, 64) : 0;
  if (!buf) {
    REXLOG_WARN("[xmow cpu34g] native memcpy self-check: no guest buffer, option off for this boot");
    return false;
  }
  std::vector<uint8_t> guest(kTam);
  uint8_t* p = REX_RAW_ADDR(buf);
  auto llenar = [&](uint32_t semilla) {
    uint32_t x = semilla * 2654435761u + 1;
    for (uint32_t i = 0; i < kTam; ++i) {
      x = x * 1103515245u + 12345u;
      p[i] = uint8_t(x >> 24);
    }
  };
  static constexpr uint32_t kN[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 64, 127, 128, 129, 200, 255, 256, 300, 513, 1000};
  uint32_t casos = 0, fallos = 0;
  std::string primero;
  auto comparar = [&](const char* que, uint32_t a, uint32_t b, uint32_t n, uint64_t r3g, uint64_t r3n) {
    ++casos;
    if (r3g == r3n && std::memcmp(guest.data(), p, kTam) == 0) return;
    if (!fallos++) primero = fmt::format("{} dst+{} src/byte {} n {} (r3 {:#x} vs {:#x})", que, a, b, n, r3g, r3n);
  };
  uint32_t semilla = 0;
  for (uint32_t dof = 0; dof < 8; ++dof) {
    for (uint32_t sof : {0u, 1u, 3u, 4u, 6u}) {
      for (uint32_t n : kN) {
        const uint32_t d = buf + 4096 + dof, s = buf + 16 + sof;
        llenar(++semilla);
        PPCContext g = ctx;
        g.r3.u64 = d; g.r4.u64 = s; g.r5.u64 = n | Alto(semilla);
        __imp__sub_82C2A290(g, base);
        std::memcpy(guest.data(), p, kTam);
        llenar(semilla);
        PPCContext h = ctx;
        h.r3.u64 = d; h.r4.u64 = s; h.r5.u64 = n | Alto(semilla);
        if (!MemcpyNativo(h, base)) h.r3.u64 = ~0ull;
        comparar("memcpy", dof, sof, n, g.r3.u64, h.r3.u64);
      }
    }
    for (uint32_t valor : {0x00u, 0xA5u, 0xDEADBE7Fu}) {  // the last one: garbage above the byte
      for (uint32_t n : kN) {
        const uint32_t d = buf + 16 + dof;
        llenar(++semilla);
        PPCContext g = ctx;
        g.r3.u64 = d; g.r4.u64 = valor; g.r5.u64 = n | Alto(semilla);
        __imp__sub_82C2A1F0(g, base);
        std::memcpy(guest.data(), p, kTam);
        llenar(semilla);
        PPCContext h = ctx;
        h.r3.u64 = d; h.r4.u64 = valor; h.r5.u64 = n | Alto(semilla);
        if (!MemsetNativo(h, base)) h.r3.u64 = ~0ull;
        comparar("memset", dof, valor, n, g.r3.u64, h.r3.u64);
      }
    }
  }
  memoria->SystemHeapFree(buf);
  if (fallos) {
    REXLOG_WARN("[xmow cpu34g] native memcpy self-check FAILED: {} of {} cases differ (first: {}); option off for this "
                "boot", fallos, casos, primero);
    return false;
  }
  REXLOG_INFO("[xmow cpu34g] native memcpy self-check passed: {} cases (memcpy every dst 0-7 / src 0,1,3,4,6 "
              "alignment, memset dst 0-7, 0-1000 bytes) identical to the guest code", casos);
  return true;
}

inline bool NativoListo(PPCContext& ctx, uint8_t* base) {
  if (!REXCVAR_GET(xmow_memcpy_nativo)) return false;
  int e = g_prueba.load(std::memory_order_acquire);
  if (e == 2) return true;
  if (e != 0) return false;
  if (!g_prueba.compare_exchange_strong(e, 1, std::memory_order_acq_rel)) return false;
  const bool ok = AutoPrueba(ctx, base);
  g_prueba.store(ok ? 2 : 3, std::memory_order_release);
  return ok;
}
}  // namespace

void InformeExperimentos(double seconds) {
  const double s = seconds > 0 ? seconds : 1;
  {
    const uint64_t ll = g_p_llamadas.Tomar(), sa = g_p_saltadas.Tomar(), ac = g_p_acumuladas.Tomar();
    const uint64_t nu = g_p_nuevas.Tomar(), ca = g_p_cambio.Tomar(), fi = g_p_fijo.Tomar(), fu = g_p_fuera.Tomar();
    const uint64_t ot = g_p_otro.Tomar();
    const uint32_t bits = g_p_bits.exchange(0, std::memory_order_relaxed);
    const uint64_t fvf = g_p_fv_fuera.Tomar(), fvs = g_p_fv_saltadas.Tomar();
    if (REXCVAR_GET(xmow_particulas_fora_de_vista) || fvs) {
      REXLOG_INFO("[xmow cpu34g] particles off-screen skip {}: {:.0f} component ticks/s, off-screen (not rendered for "
                  "{:.1f} s) {:.0f}/s, skipped {:.0f}/s ({:.1f} % of all ticks)",
                  REXCVAR_GET(xmow_particulas_fora_de_vista) ? "ON" : "off", ll / s, double(kFueraDeVistaS), fvf / s,
                  fvs / s, ll ? 100.0 * fvs / ll : 0.0);
    }
    if (REXCVAR_GET(xmow_particulas_meia_taxa) || sa) {  // sa: half rate skips only (off-screen ones above)
      REXLOG_INFO("[xmow cpu34g] particles half rate {}: {:.0f} component ticks/s, skipped {:.0f}/s ({:.1f} %), "
                  "ran with the skipped time {:.0f}/s; ran at once: new or gap {:.0f}/s, state changed {:.0f}/s "
                  "(flag bits {:#010x}), fixed time {:.0f}/s, frontend/paused {:.0f}/s, other caller or thread "
                  "{:.0f}/s; {} components tracked",
                  REXCVAR_GET(xmow_particulas_meia_taxa) ? "ON" : "off", ll / s, sa / s, ll ? 100.0 * sa / ll : 0.0,
                  ac / s, nu / s, ca / s, bits, fi / s, fu / s, ot / s, g_p_rastreados.load(std::memory_order_relaxed));
    }
  }
  {
    const uint64_t ll = g_h_llamadas.Tomar(), sa = g_h_saltadas.Tomar(), me = g_h_menu.Tomar();
    const uint64_t pa = g_h_pausa.Tomar(), fu = g_h_fuera.Tomar();
    const uint64_t db = g_h_dobles.Tomar(), re = g_h_recuperadas.Tomar();
    if (REXCVAR_GET(xmow_hud_meia_taxa) || sa) {
      REXLOG_INFO("[xmow cpu34g] HUD half rate {}: {:.1f} GFx ticks/s, skipped {:.1f}/s, advanced with two frames' time "
                  "{:.1f}/s (list 1 deltas one clamp would have cut {:.1f}/s; clamp {} s); ran as the original: real "
                  "time movie open {:.1f}/s, paused {:.1f}/s, frontend {:.1f}/s",
                  REXCVAR_GET(xmow_hud_meia_taxa) ? "ON" : "off", ll / s, sa / s, db / s, re / s,
                  ComoFloat(g_h_clamp_bits.load(std::memory_order_relaxed)), me / s, pa / s, fu / s);
    }
  }
  {
    Ranura t;
    for (Ranura& r : g_ranuras) {  // statistics only: a count racing this reset may be counted twice
      t.cpy += r.cpy; t.cpy_bytes += r.cpy_bytes; t.cpy_guest += r.cpy_guest;
      t.set += r.set; t.set_bytes += r.set_bytes; t.set_guest += r.set_guest;
      r = Ranura{};
    }
    const int e = g_prueba.load(std::memory_order_relaxed);
    if (REXCVAR_GET(xmow_memcpy_nativo) || t.cpy || t.set) {
      REXLOG_INFO("[xmow cpu34g] native memcpy {}: memcpy {:.0f}/s native ({:.2f} MB/s), {:.0f}/s guest (overlap or "
                  "out of range); memset {:.0f}/s native ({:.2f} MB/s), {:.0f}/s guest; self-check {}",
                  REXCVAR_GET(xmow_memcpy_nativo) ? "ON" : "off", t.cpy / s, t.cpy_bytes / s / 1048576.0,
                  t.cpy_guest / s, t.set / s, t.set_bytes / s / 1048576.0, t.set_guest / s,
                  e == 2 ? "passed" : e == 3 ? "FAILED (off for this boot)" : e == 1 ? "running" : "not run yet");
    }
  }
}

}  // namespace xmow::cpu34g

REX_HOOK_RAW(sub_82C2A290) {
  using namespace xmow::cpu34g;
  if (NativoListo(ctx, base)) {
    Ranura& r = MiRanura();
    if (MemcpyNativo(ctx, base)) {
      ++r.cpy;
      r.cpy_bytes += ctx.r5.u32;
      return;
    }
    ++r.cpy_guest;
  }
  __imp__sub_82C2A290(ctx, base);
}

REX_HOOK_RAW(sub_82C2A1F0) {
  using namespace xmow::cpu34g;
  if (NativoListo(ctx, base)) {
    Ranura& r = MiRanura();
    if (MemsetNativo(ctx, base)) {
      ++r.set;
      r.set_bytes += ctx.r5.u32;
      return;
    }
    ++r.set_guest;
  }
  __imp__sub_82C2A1F0(ctx, base);
}

REX_EXTERN(__imp__sub_82847F58);
REX_HOOK_RAW(sub_82847F58) {
  using namespace xmow::cpu34g;
  const bool media = REXCVAR_GET(xmow_particulas_meia_taxa);
  const bool fuera_on = REXCVAR_GET(xmow_particulas_fora_de_vista);  // 0.1.34h
  const bool on = media || fuera_on;
  if (on != g_part_antes) {  // only the game thread changes it after the first call; stale state is dropped
    if (g_hilo_juego == std::thread::id() || g_hilo_juego == std::this_thread::get_id()) g_estados.clear();
    g_part_antes = on;
  }
  if (!on) {
    __imp__sub_82847F58(ctx, base);
    return;
  }
  if (ctx.lr != kLrTickComponentes) {
    g_p_otro.Sumar();
    __imp__sub_82847F58(ctx, base);
    return;
  }
  if (g_hilo_juego == std::thread::id()) g_hilo_juego = std::this_thread::get_id();
  if (g_hilo_juego != std::this_thread::get_id()) {
    g_p_otro.Sumar();
    __imp__sub_82847F58(ctx, base);
    return;
  }
  g_p_llamadas.Sumar();
  const uint32_t c = ctx.r3.u32;
  const float dt = float(ctx.f1.f64);
  const uint32_t t = TiempoMundo(base);
  if (t != g_tiempo_visto) {
    g_tiempo_visto = t;
    if ((++g_quadro & 511) == 0) {  // forget components not ticked for 64 frames (destroyed, address reused)
      for (auto it = g_estados.begin(); it != g_estados.end();) {
        it = (g_quadro - it->second.quadro > 64) ? g_estados.erase(it) : std::next(it);
      }
    }
  }
  auto [it, nuevo] = g_estados.try_emplace(c);
  Estado& e = it->second;
  const uint32_t q = g_quadro;
  if (nuevo || q - e.quadro > 4) e = Estado{};  // fresh: no pending time
  bool saltar = false, saltar_fuera = false;
  if (!XmowMapaDeJogo() || t == 0 || !(dt > 0.0f)) {
    g_p_fuera.Sumar();
  } else if (nuevo || e.quadro + 1 != q) {
    e.seguidos = 0;
    if (!nuevo && e.quadro == q) {
      g_p_otro.Sumar();  // a second call in the same frame
    } else {
      g_p_nuevas.Sumar();
    }
  } else {
    Estado ahora;
    LeerFirma(base, c, ahora);
    if (ahora.flags != e.flags || ahora.acum != e.acum || ahora.plantilla != e.plantilla || ahora.datos != e.datos ||
        ahora.num != e.num) {
      g_p_cambio.Sumar();
      g_p_bits.fetch_or(ahora.flags ^ e.flags, std::memory_order_relaxed);
      e.pendiente = 0;  // activated / reset / rebuilt since: only its own DeltaTime
      e.seguidos = 0;
    } else if (!ahora.plantilla || REX_LOAD_U8(ahora.plantilla + 60) == 1) {
      g_p_fijo.Sumar();
    } else {
      // 0.1.34h: LastRenderTime (+432) against WorldInfo +864, the same floats this Tick compares for
      // SecondsBeforeInactive. Written by the render thread while the proxy is drawn (a racy aligned 32-bit read).
      const bool fuera_de_vista = fuera_on && e.seguidos >= kFueraMinSeguidos &&
                                  ComoFloat(t) - ComoFloat(REX_LOAD_U32(c + 432)) > kFueraDeVistaS;
      if (fuera_de_vista) {
        g_p_fv_fuera.Sumar();
        saltar_fuera = e.saltos < kFueraCada - 1 && e.pendiente + dt <= kFueraMaxPendiente;
      } else if (media && e.corrio && (((q ^ ((c * 2654435761u) >> 31)) & 1) != 0)) {
        saltar = true;
      }
    }
  }
  const uint16_t seguidos = e.seguidos < 0xFFFF ? uint16_t(e.seguidos + 1) : e.seguidos;
  e.quadro = q;
  e.seguidos = seguidos;
  if (saltar || saltar_fuera) {
    e.pendiente += dt;
    e.corrio = false;
    ++e.saltos;
    (saltar_fuera ? g_p_fv_saltadas : g_p_saltadas).Sumar();
    return;
  }
  float resto = e.pendiente;  // kept while paused (DeltaTime 0), added at the next tick that moves
  if (resto > 0.0f && dt > 0.0f) {
    ctx.f1.f64 = double(dt + resto);
    g_p_acumuladas.Sumar();
    resto = 0;
  }
  __imp__sub_82847F58(ctx, base);
  Estado& f = g_estados[c];  // found again: a nested tick through the same loop could have pruned the map
  f.quadro = q;
  f.corrio = true;
  f.pendiente = resto;
  f.seguidos = seguidos;
  f.saltos = 0;
  LeerFirma(base, c, f);
  g_p_rastreados.store(uint32_t(g_estados.size()), std::memory_order_relaxed);
}

REX_EXTERN(__imp__sub_822AF4A8);
REX_HOOK_RAW(sub_822AF4A8) {
  using namespace xmow::cpu34g;
  // 0.1.34i review: only while a diagnostic is on (stack sampling or HUD half rate), never in normal play
  if (REXCVAR_GET(xmow_amostragem_pilas) || REXCVAR_GET(xmow_hud_meia_taxa)) LogPeliculas(base);
  if (!REXCVAR_GET(xmow_hud_meia_taxa)) {
    g_hud_saltado = false;
    __imp__sub_822AF4A8(ctx, base);
    return;
  }
  g_h_llamadas.Sumar();
  if (!g_h_clamp_visto.exchange(true, std::memory_order_relaxed)) {
    const uint32_t bits = REX_LOAD_U32(kClampGfx);
    g_h_clamp_bits.store(bits, std::memory_order_relaxed);
    REXLOG_INFO("[xmow cpu34g] HUD half rate: GFx delta clamp (0x82086AFC) = {} s, list 1 only; the tick after a "
                "skipped one clamps each of the two frames by itself (0.1.34h)", ComoFloat(bits));
  }
  const uint32_t t = TiempoMundo(base);
  const bool pausa = t == 0 || t == g_hud_tiempo;
  g_hud_tiempo = t;
  const uint32_t motor = REX_LOAD_U32(kGGFxEngine);
  bool apto = false;
  if (!XmowMapaDeJogo()) {
    g_h_fuera.Sumar();
  } else if (pausa) {
    g_h_pausa.Sumar();
  } else if (!motor || !PeliculasDeJuego(base, motor)) {
    g_h_menu.Sumar();
  } else {
    apto = true;
  }
  if (apto && !g_hud_saltado) {
    // What the skipped call would have stored in each movie+56 (f30 / f29 of the original).
    g_hud_salto_juego = ComoFloat(t);
    const uint32_t w = REX_LOAD_U32(kGWorld), nivel = REX_LOAD_U32(w + 80), actores = REX_LOAD_U32(nivel + 60);
    g_hud_salto_real = ComoFloat(REX_LOAD_U32(REX_LOAD_U32(actores) + 868));  // t != 0: the chain is not null
    g_hud_saltado = true;
    g_h_saltadas.Sumar();
    return;
  }
  const bool doble = apto && g_hud_saltado;
  g_hud_saltado = false;
  if (doble && TickGfxDosQuadros(ctx, base, motor)) {
    g_h_dobles.Sumar();
    return;
  }
  // Not fit (frontend, paused, real time movie) right after a skip: the original, the skipped frame's time clamped
  // with this one (paused: world time did not move, so nothing is lost).
  __imp__sub_822AF4A8(ctx, base);
}
