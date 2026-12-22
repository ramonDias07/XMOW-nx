// XMOW - the port's menu, following modelo-menu-port (ports criados/modelo-menu-port: LEIA-ME.md, codigo/menu_rapido.h,
// codigo/menu_avancado.h; the compiled reference is the Budokai 3 deko port, Budokai3-nx app/src/main.cpp) and, since
// 0.1.39, the Lost Planet 3 menu (lp3-nx app/src/game_menu.cpp): same open combo, tab order, row order, ON/OFF values,
// "*" restart rows and saving on close. The renderer is still the overlay below (no ImGui).
//
// 0.1.39: ONE menu with tabs. L / R switch tabs (wrapping), each tab remembers its row.
//   + and - together : opens the menu (always on the SETTINGS tab) and closes it again. + alone also closes it.
//   Tabs in order: SETTINGS, ACHIEVEMENTS (6 per page with icons, A = detail card, B = back from the card, unlock toast;
//   catalog, state and icons from the game's own XDBF at run time), CONTROLS, then the developer / advanced tabs
//   (GRAPHICS, FRAME PACING, GPU AND CACHE, DEKO RENDERING, AUDIO, PORT FIXES, LOGS AND DIAGNOSTICS) and, only with
//   xmow_bench.toml beside the NRO, TESTS (the options tabs are tables in xmow_menu_tabelas.h).
//   The old L + R + Right / L + R + Left shortcuts are gone. (L3 + R3 is the SDK's frame capture: not handled here, it
//   keeps working with a menu open.)
//
// 1.0.2: the menu is a picture in Lost Planet 3's look (tabs, name / value rows, help, buttons), drawn on the CPU in the
// console's font (gow2_painel.h, from gears2-nx) and blended over the game by the deko3d presenter
// (rex/ui/superposicion.h: FijarPainel, sdk patch 1048); no ImGui, which would move presentation to the UI thread.
//
// Behaviour (template):
//  - Up / Down move the row (wrapping), Left / Right / A change the value (Left goes back), A on RESTORE DEFAULTS /
//    FACTORY SETTINGS runs it (twice). The title row shows "(L) TAB (R)", the tab number and the row number; rows scroll
//    in a 13-row window.
//  - Rows without "*" apply LIVE (the cvar is set at once). Rows with "*" are only read at start: the new value is kept
//    in the menu (pendientes), shown with "(NEXT START)" while it differs from the running one, and written when the menu
//    closes (the cvar is not touched: the init-only ones only go to the config file).
//  - SAVING: when the menu closes (+ or the combo) every key of the menu is written to xmow.toml if anything changed. No
//    SAVE rows, B does nothing outside an achievement's card or the bench list (it goes back there).
//  - While the menu is open the game sees the controller idle; after closing, the game's input stays blocked until every
//    button is released (the + that closed it never reaches the game), and the + - chord never leaks.
//  - The write rewrites only the menu's keys inside xmow.toml, keeping every other line and comment (see EscribirConfig:
//    rex::cvar::SaveConfig is NOT used, it would rewrite the whole file).
//  - RESTORE DEFAULTS (A twice) resets every cvar of the menu to the user's defaults: the values of xmow_padrao.toml
//    beside the NRO when that file exists (read at start, no rebuild needed to change them), else the compiled-in ones.
//    FACTORY SETTINGS (A twice) goes back to the port's original values (kFabrica in xmow_menu_tabelas.h).
//  - An option lives in exactly one tab. SETTINGS shows some table options through a generic row (kOpcion).
//
// Threads: the filter runs on the input thread (Switch input driver, every poll of a connected controller). All menu
// state is behind one mutex; cvars are written with rex::cvar::SetFlagByName (the registry's own lock). No std::thread
// (ENOSYS in this toolchain).

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/input/filtro_mando.h>
#include <rex/logging.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/superposicion.h>

#if defined(__SWITCH__)
#include <switch.h>
#include <rex/ui/switch_saltynx.h>
#include <rex/ui/window_switch.h>  // 0.1.34r: g_saida_1440_recusada / g_saida_1080_recusada (the OUTPUT row's REFUSED label)
#endif

#include "gow2_menu.h"
#include "gow2_painel.h"  // 1.0.2: the menu drawn in Lost Planet 3's look
#include "xmow_bench.h"
#include "xmow_cpu_clock.h"  // 0.1.35: Pausado() for the CPU CLOCK row
#include "xmow_menu_tabelas.h"

// 0.1.35: the tier the automatic handheld resolution holds now (xmow_resolucao_interna.cpp): 100, 75 or 0 = none yet.
namespace xmow::resolucao {
int32_t EscalaAutoAtual();
}

// 0.1.33d: a live change restarts the 10 s report windows (the port's and the renderer's in sdk-g2 destinos.cpp, the
// profiler's in switch_perf.cpp), so each side of an A/B made with the menu open has whole windows.
namespace rex::x360 {
extern std::atomic<uint32_t> g_xmow_reinicio_informes;
}
#if defined(__SWITCH__)
extern "C" void RexSwitchPerfReiniciarVentana(void);
#endif

namespace gow2::menu {
namespace {

using namespace tablas;

// ---- Buttons (HidNpadButton_* bits, as the input driver passes them: the buttons HELD at this poll) ----
#if defined(__SWITCH__)
constexpr uint64_t kBotonA = HidNpadButton_A;
constexpr uint64_t kBotonB = HidNpadButton_B;
constexpr uint64_t kBotonL = HidNpadButton_L;
constexpr uint64_t kBotonR = HidNpadButton_R;
constexpr uint64_t kArriba = HidNpadButton_Up | HidNpadButton_StickLUp;
constexpr uint64_t kAbajo = HidNpadButton_Down | HidNpadButton_StickLDown;
constexpr uint64_t kIzquierda = HidNpadButton_Left | HidNpadButton_StickLLeft;
constexpr uint64_t kDerecha = HidNpadButton_Right | HidNpadButton_StickLRight;
constexpr uint64_t kBotonMas = HidNpadButton_Plus;                            // + closes the menu (and saves)
constexpr uint64_t kAcordeRapido = HidNpadButton_Plus | HidNpadButton_Minus;  // + and - together: opens / closes the menu
#else
constexpr uint64_t kBotonA = 0, kBotonB = 0, kBotonL = 0, kBotonR = 0, kArriba = 0, kAbajo = 0, kIzquierda = 0,
                   kDerecha = 0, kBotonMas = 0, kAcordeRapido = 0;
#endif
constexpr uint64_t kControles =
    kArriba | kAbajo | kIzquierda | kDerecha | kBotonA | kBotonB | kBotonL | kBotonR | kBotonMas;

constexpr size_t kColumnas = 44;  // overlay columns

constexpr char kAvisoFallo[] = "COULD NOT WRITE THE CONFIG FILE. CHECK THE SD CARD.";
constexpr char kSufijoReinicio[] = " * RESTART THE GAME TO APPLY THIS SETTING.";
constexpr char kAyudaPruebas[] =
    "AUTOMATIC TESTS FROM XMOW BENCH.TOML BESIDE XMOW.NRO. PAUSE THE GAME FIRST, THEN A STARTS A TEST: IT CHANGES THE "
    "OPTIONS BY ITSELF, MEASURES AND PUTS EVERYTHING BACK. THE CORNER SHOWS THE STEP, THEN DONE. B ABORTS. NOTHING IS "
    "SAVED. A LIVE TEST IS PLAYED NORMALLY; A ON TESTS STOPS IT.";
// Footer hint lines (44 columns; the font has no lower case). Restart row selected: the LP3 note "* Must restart ...".

int Siguiente(int indice, int total, int direccion) { return (indice + total + direccion) % total; }

// Upper case (the font has only capitals) and cut to `maximo` characters (the box width by default) with "...".
// Control characters (a line break inside a game string) become spaces: the overlay uses them as markers.
std::string TextoMenu(std::string_view fuente, size_t maximo = kColumnas) {
  std::string texto(fuente);
  std::ranges::transform(texto, texto.begin(), [](char c) {
    if (static_cast<unsigned char>(c) < 0x20) return ' ';
    return c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
  });
  if (texto.size() > maximo) texto.replace(maximo - 3, std::string::npos, "...");
  return texto;
}

// First row of a window of `visibles` rows that keeps `fila` inside it (the selected row near the middle).
int InicioVentana(int fila, int total, int visibles) {
  return std::clamp(fila - visibles / 2, 0, std::max(0, total - visibles));
}

// "1" and "1.0" are the same value.
bool MismoValor(std::string_view a, std::string_view b) {
  if (a == b) return true;
  const std::string izquierda(a), derecha(b);
  char* fin_i = nullptr;
  char* fin_d = nullptr;
  const double x = std::strtod(izquierda.c_str(), &fin_i);
  const double y = std::strtod(derecha.c_str(), &fin_d);
  return !izquierda.empty() && !derecha.empty() && *fin_i == '\0' && *fin_d == '\0' && std::abs(x - y) < 1e-6;
}

// Docked or handheld, as the SDK's window decides it (Reverse-NX's mode when it is active).
bool EnBase() {
#if defined(__SWITCH__)
  // 0.1.34r: the SDK's single docked check (the window, the internal resolution and the output trial use it too).
  return rex::ui::switch_saltynx::EnBaseEfectiva();
#else
  return false;
#endif
}

// =====================================================================================================================
// The keys of both menus and how they are read, set, saved and restored. Everything here runs with the menu mutex held.
// =====================================================================================================================

struct Clave {
  std::string nombre;
  std::string compilado;  // compiled-in default (FlagEntry::default_value): what the game uses when the key is not in the file
  std::string defecto;    // what RESTORE DEFAULTS sets: the value in xmow_padrao.toml when it lists the key, else `compilado`
  std::string fabrica;    // what FACTORY SETTINGS sets: the port's original value (kFabrica), else `compilado`
  bool texto = false;     // string cvar: quoted in the TOML
};

struct Datos {
  std::filesystem::path config;                    // xmow.toml beside the NRO (XmowApp::OnConfigurePaths)
  std::vector<Clave> claves;                       // every cvar of both menus that exists in this build
  std::map<std::string, std::string> pendientes;   // * changes not written yet (written when the menu closes)
  std::map<std::string, std::string> guardados;    // * values written in this session (the cvar may not take them)
  bool sucio = false;                              // something changed since the last write: closing the menu saves
  bool padrao = false;                             // xmow_padrao.toml was found beside xmow.toml at start
  rex::system::AchievementManager* conquistas = nullptr;  // the kernel's catalog / unlock state (null: no menu)
  rex::system::AchievementListenerHandle oyente = 0;      // its unlock toast listener
};
Datos& LosDatos() {
  static Datos d;
  return d;
}

const Clave* BuscarClave(std::string_view nombre) {
  for (const Clave& c : LosDatos().claves) {
    if (c.nombre == nombre) return &c;
  }
  return nullptr;
}
bool Existe(std::string_view nombre) { return BuscarClave(nombre) != nullptr; }

bool PadraoCarregado() { return LosDatos().padrao; }

// What the menu shows and the close writes: a pending * change, else a written * value, else the cvar.
std::string Valor(const std::string& nombre) {
  const Datos& d = LosDatos();
  if (const auto p = d.pendientes.find(nombre); p != d.pendientes.end()) return p->second;
  if (const auto g = d.guardados.find(nombre); g != d.guardados.end()) return g->second;
  return rex::cvar::GetFlagByName(nombre);
}
bool Cierto(const std::string& nombre) { return Valor(nombre) == "true"; }
int Numero(const std::string& nombre) { return std::atoi(Valor(nombre).c_str()); }

// Live change: the cvar now.
bool FijarVivo(const std::string& nombre, const std::string& valor) {
  const bool ok = rex::cvar::SetFlagByName(nombre, valor);
  if (ok) {
    LosDatos().sucio = true;
    XMOW_LOG_CONTEXTO("[xmow menu] {}={} (report windows restart here)", nombre, valor);
    rex::x360::g_xmow_reinicio_informes.fetch_add(1, std::memory_order_relaxed);
#if defined(__SWITCH__)
    RexSwitchPerfReiniciarVentana();
#endif
  } else {
    REXLOG_WARN("[xmow menu] {}={} REJECTED by the cvar", nombre, valor);
  }
  return ok;
}

// "*" change: kept in the menu until it closes (then written to the file only).
void FijarReinicio(const std::string& nombre, const std::string& valor) {
  LosDatos().pendientes[nombre] = valor;
  LosDatos().sucio = true;
  XMOW_LOG_CONTEXTO("[xmow menu] {}={} (*: pending until the menu closes, applies after a restart)", nombre, valor);
}

// 0.1.39: a "*" row whose chosen value differs from the one the game is running with: "(NEXT START)".
bool PendienteDeReinicio(const std::string& nombre) {
  return !MismoValor(Valor(nombre), rex::cvar::GetFlagByName(nombre));
}

// 0.1.34q: is this cvar a "*" row (restart only)? The language row of the settings tab is one too.
bool EsReinicio(const std::string& nombre) {
  if (nombre == "language") return true;
  for (const AdvancedCategory& c : kCategories) {
    for (const AdvancedOption& o : c.options) {
      if (o.restart && nombre == o.cvar) return true;
    }
  }
  return false;
}

// 0.1.34 (the bench, xmow_bench.cpp): a test may change only a live row of the advanced menu that this build has.
// 0.1.34b: the value must be of the cvar's type (a float for an integer option would be cut silently); double options
// are refused (their text form keeps 6 decimals, so the value before the test could not be put back exactly).
std::string ValidarBench(const std::string& cvar, char tipo) {
  for (const AdvancedCategory& c : kCategories) {
    for (const AdvancedOption& o : c.options) {
      if (cvar != o.cvar) continue;
      if (o.restart) return "(R) OPTION " + cvar;
      if (!Existe(cvar)) return "NOT IN THIS BUILD: " + cvar;
      const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(cvar);
      if (!info) return "NOT IN THIS BUILD: " + cvar;
      using T = rex::cvar::FlagType;
      switch (info->type) {
        case T::Boolean:
          return tipo == 'b' ? std::string() : "NOT A TRUE/FALSE VALUE FOR " + cvar;
        case T::Int32:
        case T::Int64:
        case T::Uint32:
        case T::Uint64:
          return tipo == 'i' ? std::string() : "NOT A WHOLE NUMBER FOR " + cvar;
        case T::String:
          return tipo == 's' ? std::string() : "NOT A TEXT VALUE FOR " + cvar;
        default:
          return "OPTION TYPE NOT SUPPORTED: " + cvar;
      }
    }
  }
  return "NOT A MENU OPTION: " + cvar;
}

// 0.1.34b (review S9): rows that do nothing while PLAY MODE is on.
bool InactivaEnModoJogo(std::string_view cvar) {
  return xmow::bench::ModoJogoEfetivo() && (cvar == "xmow_amostragem_pilas" || cvar == "xmow_log_hitch_ms");
}
std::filesystem::path ArchivoBench() { return LosDatos().config.parent_path() / "xmow_bench.toml"; }

std::string Recortar(std::string_view s) {
  const size_t a = s.find_first_not_of(" \t");
  if (a == std::string_view::npos) return {};
  const size_t b = s.find_last_not_of(" \t");
  return std::string(s.substr(a, b - a + 1));
}

std::string LineaToml(const Clave& c, const std::string& valor) {
  if (!c.texto) return c.nombre + " = " + valor;
  std::string escapado;
  for (const char ch : valor) {
    if (ch == '\\' || ch == '"') escapado += '\\';
    escapado += ch;
  }
  return c.nombre + " = \"" + escapado + "\"";
}

// Writes the menu's keys into xmow.toml WITHOUT rewriting the rest of it. rex::cvar::SaveConfig (sdk-g2
// src/core/cvar.cpp) is not used: it truncates the file and writes back only "# Auto-generated" plus every cvar whose
// value differs from its default, so it would drop all the comments of xmow.toml, write cvars the port changes at run
// time (video_mode_width / height at 540p, for one), and write nothing at all when every cvar is at its default (a
// RESTORE DEFAULTS would leave the old file in place). Here:
//  - a top-level `key = value` line of a menu key is replaced with the current value (also when it is the default:
//    an explicit line in the file stays explicit);
//  - a menu key that is not in the file is appended only if its value differs from the default;
//  - every other line (comments, other keys, tables) is kept as it was, and the file's line ending (LF / CRLF) too.
// 0.1.33c (review F3): keys the menu shows but never stores (an image-breaking probe): written as their default.
bool NuncaGuardar(const std::string& nombre) {
  return nombre == "xmow_diag_custo_dibujo" || nombre == "xmow_diag_pular_aditivos";  // 0.1.34i: the additive skip too
}

bool EscribirConfig() {
  const Datos& d = LosDatos();
  std::vector<std::string> lineas;
  bool crlf = false;
  {
    std::ifstream entrada(d.config, std::ios::binary);
    std::string linea;
    while (std::getline(entrada, linea)) {
      if (!linea.empty() && linea.back() == '\r') {
        linea.pop_back();
        crlf = true;
      }
      lineas.push_back(std::move(linea));
    }
  }
  std::vector<bool> escrita(d.claves.size(), false);
  size_t tabla = lineas.size();  // first [table] header: the cvars are the keys before it
  constexpr std::string_view kCabecera = "# ---- Port menu (written by the + - menu) ----";
  // Files written before 0.1.39 carry the old header: it counts as the header (no second one is added).
  constexpr std::string_view kCabeceraAntigua = "# ---- Port menu (written by the + - and L + R + Right menus) ----";
  bool hay_cabecera = false;
  for (size_t i = 0; i < lineas.size() && i < tabla; ++i) {
    const std::string t = Recortar(lineas[i]);
    if (t == kCabecera || t == kCabeceraAntigua) hay_cabecera = true;
    if (t.empty() || t[0] == '#') continue;
    if (t[0] == '[') {
      tabla = i;
      break;
    }
    const size_t igual = t.find('=');
    if (igual == std::string::npos) continue;
    const std::string clave = Recortar(std::string_view(t).substr(0, igual));
    for (size_t j = 0; j < d.claves.size(); ++j) {
      if (d.claves[j].nombre == clave) {
        lineas[i] = LineaToml(d.claves[j], NuncaGuardar(d.claves[j].nombre) ? d.claves[j].compilado
                                                                              : Valor(d.claves[j].nombre));
        escrita[j] = true;
        break;
      }
    }
  }
  std::vector<std::string> nuevas;
  for (size_t j = 0; j < d.claves.size(); ++j) {
    if (escrita[j] || NuncaGuardar(d.claves[j].nombre)) continue;
    const std::string valor = Valor(d.claves[j].nombre);
    // Compared with the COMPILED default (what the game uses without the line), not with xmow_padrao.toml's value.
    if (!MismoValor(valor, d.claves[j].compilado)) nuevas.push_back(LineaToml(d.claves[j], valor));
  }
  const size_t anadidas = nuevas.size();
  if (!nuevas.empty()) {
    if (!hay_cabecera) {
      nuevas.insert(nuevas.begin(), std::string(kCabecera));
      if (tabla > 0 && !Recortar(lineas[tabla - 1]).empty()) nuevas.insert(nuevas.begin(), std::string());
    }
    lineas.insert(lineas.begin() + std::ptrdiff_t(tabla), nuevas.begin(), nuevas.end());
  }
  // 0.1.34q: written to xmow.toml.tmp first and renamed over the file, so a full card or a failed write never leaves a
  // truncated xmow.toml: the old file stays whenever the temporary one is not complete.
  const std::filesystem::path temporal = d.config.string() + ".tmp";
  bool ok = false;
  {
    std::ofstream salida(temporal, std::ios::binary | std::ios::trunc);
    for (const std::string& linea : lineas) salida << linea << (crlf ? "\r\n" : "\n");
    salida.flush();
    ok = bool(salida);
    salida.close();
    ok = ok && !salida.fail();
  }
  std::error_code ec;
  bool conservar_temporal = false;
  if (ok) {
    std::filesystem::rename(temporal, d.config, ec);
    if (ec) {
      // Horizon / newlib may refuse to rename over an existing file: move the old one aside, rename, and put the old
      // one back if that fails too.
      const std::filesystem::path antiguo = d.config.string() + ".old";
      std::error_code ec2;
      std::filesystem::remove(antiguo, ec2);
      ec2.clear();
      std::filesystem::rename(d.config, antiguo, ec2);
      if (!ec2) {
        std::error_code ec3;
        std::filesystem::rename(temporal, d.config, ec3);
        if (ec3) {
          std::error_code ec4;
          std::filesystem::rename(antiguo, d.config, ec4);
          ok = false;
          // If the old file could not be put back either, keep the new one as xmow.toml.tmp (the boot restores
          // xmow.toml.old) instead of deleting it below.
          if (ec4) conservar_temporal = true;
        } else {
          std::error_code ec4;
          std::filesystem::remove(antiguo, ec4);
        }
      } else {
        ok = false;
      }
    }
  }
  if (!ok && !conservar_temporal) {
    std::error_code ec5;
    std::filesystem::remove(temporal, ec5);
  }
  if (ok) {
    XMOW_LOG_CONTEXTO("[xmow menu] saved {} ({} menu keys, {} of them added to the file)", d.config.string(),
                d.claves.size(), anadidas);
  } else {
    REXLOG_ERROR("[xmow menu] could not write {}", d.config.string());
  }
  return ok;
}

// Saving (0.1.39: when the menu closes): the pending "*" changes become written ones, then the config file.
bool GuardarTodo() {
  Datos& d = LosDatos();
  for (auto& [nombre, valor] : d.pendientes) {
    // 0.1.34q: "*" rows go to the file only: the running cvar is not touched (no cvar refuses a live change by itself,
    // and applying one mid-session crashed the game with FOG VOLUMES). They apply after a restart, as the help says.
    d.guardados[nombre] = valor;
  }
  d.pendientes.clear();
  const bool ok = EscribirConfig();
  if (ok) d.sucio = false;
  return ok;
}

// 0.1.39: reads xmow_padrao.toml beside xmow.toml (once, at Instalar): `key = value` lines before the first [table]; a
// key the menu knows becomes that key's RESTORE DEFAULTS value. Strings are quoted, "#" starts a comment. No file: the
// compiled-in defaults stay (and a later change of the file needs no rebuild, only a restart of the game).
void CargarPadrao() {
  Datos& d = LosDatos();
  d.padrao = false;
  const std::filesystem::path ruta = d.config.parent_path() / "xmow_padrao.toml";
  std::error_code ec;
  if (!std::filesystem::exists(ruta, ec)) {
    REXLOG_INFO("[xmow menu] no {}: RESTORE DEFAULTS uses the compiled-in defaults", ruta.string());
    return;
  }
  std::ifstream entrada(ruta, std::ios::binary);
  std::string linea;
  size_t usadas = 0;
  while (std::getline(entrada, linea)) {
    const std::string t = Recortar(linea);
    if (t.empty() || t[0] == '#') continue;
    if (t[0] == '[') break;
    const size_t igual = t.find('=');
    if (igual == std::string::npos) continue;
    const std::string nombre = Recortar(std::string_view(t).substr(0, igual));
    std::string valor = Recortar(std::string_view(t).substr(igual + 1));
    if (!valor.empty() && valor[0] == '"') {
      std::string texto;
      size_t i = 1;
      for (; i < valor.size() && valor[i] != '"'; ++i) {
        if (valor[i] == '\\' && i + 1 < valor.size()) ++i;
        texto += valor[i];
      }
      valor = texto;
    } else if (const size_t comentario = valor.find('#'); comentario != std::string::npos) {
      valor = Recortar(std::string_view(valor).substr(0, comentario));
    }
    for (Clave& c : d.claves) {
      if (c.nombre == nombre) {
        c.defecto = valor;
        ++usadas;
        break;
      }
    }
  }
  d.padrao = true;
  REXLOG_INFO("[xmow menu] {}: {} menu keys will use its values on RESTORE DEFAULTS", ruta.string(), usadas);
}

// RESTORE DEFAULTS (`fabrica` false): every key of the menu to the user's default (xmow_padrao.toml, else the compiled
// one); FACTORY SETTINGS (`fabrica` true): to the port's original value. Then saved.
bool RestaurarTodo(bool fabrica) {
  Datos& d = LosDatos();
  d.pendientes.clear();
  for (const Clave& c : d.claves) {
    const std::string& valor = fabrica ? c.fabrica : c.defecto;
    if (EsReinicio(c.nombre)) {
      // 0.1.34q: a "*" row: the value goes to the file only, the running cvar keeps its value until a restart.
      d.guardados[c.nombre] = valor;
      XMOW_LOG_CONTEXTO("[xmow menu] restore {}={} (*: file only, applies after a restart)", c.nombre, valor);
    } else if (rex::cvar::SetFlagByName(c.nombre, valor)) {
      d.guardados.erase(c.nombre);
      XMOW_LOG_CONTEXTO("[xmow menu] restore {}={}", c.nombre, valor);
    } else {
      d.guardados[c.nombre] = valor;  // init-only: the value goes to the file, applies after a restart
      XMOW_LOG_CONTEXTO("[xmow menu] restore {}={} (*: applies after a restart)", c.nombre, valor);
    }
  }
  XMOW_LOG_CONTEXTO("[xmow menu] restore {}: {} cvars reset", fabrica ? "factory settings" : "defaults", d.claves.size());
  const bool ok = EscribirConfig();
  if (ok) d.sucio = false;
  return ok;
}

// =====================================================================================================================
// Settings tab (the first tab; the + - menu opens on it)
// =====================================================================================================================

// Output heights (window_switch.cpp accepts the same lists). 612 / 480 / 360 match the internal resolutions.
// 0.1.34r: 1440 (docked) and 1080 (handheld) are the experimental ones: bigger than the mode's native size (1080 / 720).
constexpr std::array<int, 8> kSalidasBase{1440, 1080, 900, 720, 612, 540, 480, 360};  // docked
constexpr std::array<int, 6> kSalidasPortatil{1080, 720, 612, 540, 480, 360};         // handheld
constexpr int kNativaBase = 1080, kNativaPortatil = 720;  // what the SDK uses for a value that is not valid, or refused
constexpr uint32_t kShaderNiebla = 2639;  // full screen height fog (xmow_niebla_altura; in xmow_omitir_ps: always off)

std::vector<uint32_t> LeerNumeros(std::string_view lista) {
  std::vector<uint32_t> salida;
  uint32_t v = 0;
  bool hay = false;
  for (const char c : std::string(lista) + ",") {
    if (c >= '0' && c <= '9') {
      v = v * 10 + uint32_t(c - '0');
      hay = true;
    } else if (hay) {
      salida.push_back(v);
      v = 0;
      hay = false;
    }
  }
  return salida;
}

// 0.1.38: one table option as a menu row, shared by MAIN's generic rows (kOpcion) and the options tabs.
// -1 when the value is not in the option's list (the menu then shows it raw).
int IndiceEleccion(const AdvancedOption& o, std::string_view valor) {
  for (size_t i = 0; i < o.choices.size(); ++i) {
    if (MismoValor(o.choices[i].value, valor)) return int(i);
  }
  return -1;
}

// "LABEL*: VALUE (NEXT START) (OFF: PLAY MODE)" without the cursor. "*" = restart row (as Lost Planet 3's menu);
// "(NEXT START)" while the chosen value differs from the one the game is running with.
// 1.0.2: RUMBLE is one row on input_vibracion_fuerza; input_vibracion = false shows as OFF (common menu rule).
constexpr std::string_view kCvarFuerza = "input_vibracion_fuerza";
std::string ValorOpcion(const AdvancedOption& o) {
  if (o.cvar == kCvarFuerza && !Cierto("input_vibracion")) return "0";
  return Valor(o.cvar);
}
std::string LineaOpcion(const AdvancedOption& o) {
  const std::string valor = ValorOpcion(o);
  const int elegido = IndiceEleccion(o, valor);
  std::string linea = fmt::format("{}{}: {}", o.label, o.restart ? "*" : "", elegido < 0 ? std::string_view(valor) : o.choices[size_t(elegido)].label);
  if (o.restart && PendienteDeReinicio(o.cvar)) linea += " (NEXT START)";
  if (InactivaEnModoJogo(o.cvar)) linea += " (OFF: PLAY MODE)";
  return linea;
}

std::string AyudaOpcion(const AdvancedOption& o) { return std::string(o.help) + (o.restart ? kSufijoReinicio : ""); }

// Left / A = the previous / next value of the list; "*" rows keep it pending until the menu closes, the others set the cvar now.
// `aviso` gets the "no effect in play mode" notice.
void CambiarOpcion(const AdvancedOption& o, int direccion, std::string& aviso) {
  const int actual = IndiceEleccion(o, ValorOpcion(o));
  const int siguiente = actual < 0 ? 0 : Siguiente(actual, int(o.choices.size()), direccion);
  const std::string valor(o.choices[size_t(siguiente)].value);
  if (o.restart) {
    FijarReinicio(o.cvar, valor);
  } else {
    if (o.cvar == kCvarFuerza) FijarVivo("input_vibracion", valor == "0" ? "false" : "true");
    FijarVivo(o.cvar, valor);
    if (InactivaEnModoJogo(o.cvar)) aviso = "NO EFFECT IN PLAY MODE: SET LOGS AND DIAGNOSTICS > PLAY MODE TO NO.";
  }
}

// =====================================================================================================================
// 1.0.2: the look of Lost Planet 3's menu (modelo-menu-port LEIA-ME 1.1; drawn on the CPU as gears2-nx does, see
// gow2_painel.h): one rounded window, the tabs on top between L and R, the rows (name left, value centered, the chosen
// one in a dark green bar with arrows), the help, the "*" note and the buttons at the bottom. The presenter blends the
// picture over the game (rex::ui::FijarPainel, sdk patch 1048).
// =====================================================================================================================

using painel::Color;
using painel::Lienzo;

constexpr Color kNegro{0.012f, 0.020f, 0.014f, 1.0f};
constexpr Color kTexto{0.88f, 1.0f, 0.90f, 1.0f};
constexpr Color kTextoTenue{0.50f, 0.66f, 0.54f, 1.0f};
constexpr Color kAcento{0.200f, 0.930f, 0.420f, 1.0f};
constexpr Color kTenue{0.090f, 0.420f, 0.190f, 1.0f};
constexpr Color kOscuro{0.050f, 0.230f, 0.105f, 1.0f};
constexpr Color kPanelColor{0.030f, 0.060f, 0.038f, 1.0f};
constexpr Color kPendiente{0.780f, 0.960f, 0.350f, 1.0f};
constexpr float kOpacidad = 0.80f;  // the black background, as LP3's default
constexpr int kLineasAyuda = 4;     // the help's rows (fixed, so the window keeps its size)

constexpr char kNota[] = "* Must restart the game to change this setting";
constexpr char kTeclas[] = "Up/Down: choose   Left/Right: change   L/R: tabs   +: close";
constexpr char kTeclasConquistas[] = "Up/Down: choose   Left/Right: page   A: details   L/R: tabs   +: close";
constexpr char kTeclasFicha[] = "Left/Right: previous/next   B: back   L/R: tabs   +: close";
constexpr char kTeclasPruebas[] = "Up/Down: choose   A: start   B: back   L/R: tabs   +: close";

Color ConAlfa(Color c, float a) {
  c.a = a;
  return c;
}

// Words wrapped to `ancho` pixels.
std::vector<std::string> Envolver(std::string_view texto, float px, float ancho) {
  std::vector<std::string> lineas;
  std::string linea;
  size_t i = 0;
  while (i < texto.size()) {
    const size_t espacio = texto.find(' ', i);
    const std::string palabra(texto.substr(i, espacio == std::string_view::npos ? std::string_view::npos : espacio - i));
    i = espacio == std::string_view::npos ? texto.size() : espacio + 1;
    if (palabra.empty()) continue;
    const std::string prueba = linea.empty() ? palabra : linea + " " + palabra;
    if (!linea.empty() && painel::AnchoTexto(prueba, px) > ancho) {
      lineas.push_back(std::move(linea));
      linea = palabra;
    } else {
      linea = prueba;
    }
  }
  if (!linea.empty()) lineas.push_back(std::move(linea));
  return lineas;
}

// Text cut to `ancho` pixels with "..." when it does not fit.
std::string Cortar(const std::string& texto, float px, float ancho) {
  if (painel::AnchoTexto(texto, px) <= ancho) return texto;
  std::string s = texto;
  while (!s.empty()) {
    do {
      s.pop_back();
    } while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80);
    if (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0xC0) s.pop_back();
    if (painel::AnchoTexto(s + "...", px) <= ancho) return s + "...";
  }
  return {};
}

// The texts were written in capitals for the old dot font. With the console's font they read as LP3's: sentences
// (`oracion`: a capital after ". ") or a name (only the first letter), the short technical words kept in capitals
// (GPU, FPS, ON / OFF...), "960X540" as "960x540", "MHZ" as "MHz".
std::string Frase(std::string_view fuente, bool oracion) {
  static constexpr std::string_view kSiglas[] = {
      "GPU", "CPU",  "FPS", "HUD", "CAS",  "FSR1", "FSR",  "RAM", "LOD", "TV",   "UI",  "SD",  "NRO", "XMOW", "HDR",
      "AA",  "FXAA", "MSAA", "LTO", "PGO", "ON",   "OFF",  "AUTO", "USB", "ID",  "UE3", "VRAM", "HD",  "OK",  "L3",
      "R3",  "ZL",   "ZR",  "L",   "R",    "B",    "X",    "Y",   "DLC", "PS",   "VS",  "EDRAM", "PNG", "BMP", "LOG",
      "SSD", "MB",   "KB",  "GB",  "PIX",  "DS3",  "LP3", "XBOX", "TOML"};
  std::string s;
  s.reserve(fuente.size());
  bool inicio = true;  // the next letter starts a sentence (or the name)
  size_t i = 0;
  while (i < fuente.size()) {
    if (!std::isalnum(static_cast<unsigned char>(fuente[i]))) {
      const char c = fuente[i];
      s += c;
      if (oracion && (c == '.' || c == '!' || c == '?') && i + 1 < fuente.size() && fuente[i + 1] == ' ') inicio = true;
      ++i;
      continue;
    }
    size_t fin = i;
    while (fin < fuente.size() && (std::isalnum(static_cast<unsigned char>(fuente[fin])) || fuente[fin] == '_')) ++fin;
    std::string palabra(fuente.substr(i, fin - i));
    std::string mayus = palabra;
    for (char& c : mayus) c = char(std::toupper(static_cast<unsigned char>(c)));
    const bool numero = std::isdigit(static_cast<unsigned char>(palabra[0]));
    const bool boton_a = mayus == "A" && ((fin < fuente.size() && fuente[fin] == ':') ||
                                          (s.size() >= 6 && std::string_view(s).substr(s.size() - 6) == "press "));
    if (numero) {
      for (char& c : palabra) c = c == 'X' ? 'x' : (c == 'Z' && palabra.ends_with("MHZ") ? 'z' : c);
    } else if (mayus == "MHZ") {
      palabra = "MHz";
    } else if (mayus == "HZ") {
      palabra = "Hz";
    } else if (boton_a || std::ranges::find(kSiglas, std::string_view(mayus)) != std::end(kSiglas)) {
      palabra = mayus;
    } else {
      for (char& c : palabra) c = char(std::tolower(static_cast<unsigned char>(c)));
      if (inicio) palabra[0] = char(std::toupper(static_cast<unsigned char>(palabra[0])));
    }
    inicio = false;
    s += palabra;
    i = fin;
  }
  return s;
}

// A row of a list: the name (left) and the value (centered in the right half).
struct FilaVista {
  std::string nombre;
  std::string valor;     // empty: an action row (RESTORE DEFAULTS), no arrows
  bool reinicio = false;   // "*": read at start only
  bool pendiente = false;  // "(next start)": the chosen value is not the running one yet
};

// "LABEL*: VALUE (NEXT START)" (the old overlay's line) split for the new look.
FilaVista SepararLinea(std::string_view linea) {
  FilaVista f;
  const size_t dos = linea.find(": ");
  std::string nombre(dos == std::string_view::npos ? linea : linea.substr(0, dos));
  std::string valor(dos == std::string_view::npos ? std::string_view{} : linea.substr(dos + 2));
  if (!nombre.empty() && nombre.back() == '*') {
    nombre.pop_back();
    f.reinicio = true;
  }
  constexpr std::string_view kProxima = " (NEXT START)";
  if (const size_t p = valor.find(kProxima); p != std::string::npos) {
    valor.erase(p, kProxima.size());
    f.pendiente = true;
  }
  f.nombre = Frase(nombre, false);
  f.valor = valor;
  for (size_t i = 1; i + 1 < f.valor.size(); ++i) {  // 1280X720 -> 1280x720
    if (f.valor[i] == 'X' && std::isdigit(static_cast<unsigned char>(f.valor[i - 1])) &&
        std::isdigit(static_cast<unsigned char>(f.valor[i + 1]))) {
      f.valor[i] = 'x';
    }
  }
  return f;
}

// The help without the old " * RESTART THE GAME..." ending (the footer has the "*" note now), as sentences.
std::string AyudaVista(std::string_view ayuda) {
  std::string texto(ayuda);
  constexpr std::string_view kFin = " * RESTART THE GAME TO APPLY THIS SETTING.";
  if (texto.ends_with(kFin)) texto.resize(texto.size() - kFin.size());
  return Frase(texto, true);
}

// The window, the tabs and the footer; the tab's content is drawn between them (lista_y .. lista_y + lista_h).
class Marco {
 public:
  explicit Marco(uint32_t w, uint32_t h) : W(w), H(h), l(Ancho(w), Alto(w, h)) {
    s = float(H) / 720.0f;
    font = std::round(22.0f * s);
    small = std::round(18.0f * s);
    linea = small * 1.3f;
    row_h = font * 1.75f;
    const float padx = 22.0f * s, pady = 12.0f * s;
    win_w = float(l.ancho());
    win_h = float(l.alto());
    ox = padx;
    oy = pady;
    cw = win_w - 2.0f * padx;
    rpad = font * 0.7f;
    tabs_h = font * 2.4f + 6.0f * s;
    pie_h = Pie(s);
    lista_y = oy + tabs_h;
    lista_h = win_h - 2.0f * pady - tabs_h - pie_h - 2.0f;
    l.Caja(0, 0, win_w, win_h, ConAlfa(kNegro, kOpacidad), 10.0f * s);
    l.Borde(0, 0, win_w, win_h, kAcento, 2.0f * s, 10.0f * s);
  }

  // The window: 88 % of the width, the list in whole rows, at most 92 % of the height.
  static uint32_t Ancho(uint32_t w) { return uint32_t(std::floor(float(w) * 0.88f)); }
  static float Pie(float s) {
    const float font = std::round(22.0f * s), small = std::round(18.0f * s);
    return font * 0.55f + small * 1.3f * float(kLineasAyuda + 1);
  }
  static uint32_t Alto(uint32_t w, uint32_t h) {
    const float s = float(h) / 720.0f;
    const float font = std::round(22.0f * s);
    const float row_h = font * 1.75f, tabs_h = font * 2.4f + 6.0f * s, pady = 12.0f * s;
    const float hueco = float(h) * 0.92f - 2.0f * pady - tabs_h - Pie(s);
    const float lista = std::max(row_h, std::floor(hueco / row_h) * row_h);
    (void)w;
    return uint32_t(std::floor(2.0f * pady + tabs_h + lista + Pie(s) + 2.0f));
  }

  // The tabs between the L and R boxes, the active one on green; when they do not all fit, a window of them around the
  // active one with "..." on the cut sides.
  void Pestanas(const std::vector<std::string>& nombres, int activa) {
    const float th = font * 1.9f;
    const float hint_w = font * 1.6f;
    auto pista = [&](float x, const char* t) {
      l.Borde(x, oy + th * 0.14f, hint_w, th * 0.72f, kTenue, 2.0f * s, 5.0f * s);
      l.Texto(x + (hint_w - painel::AnchoTexto(t, font)) * 0.5f, oy + (th - font) * 0.5f, t, font, kTextoTenue);
    };
    pista(ox, "L");
    pista(ox + cw - hint_w, "R");
    const int n = int(nombres.size());
    const float sep = font * 1.1f, tpad = font * 0.45f;
    const float puntos = painel::AnchoTexto("...", font) + sep;
    const float hueco = cw - 2.0f * (hint_w + font * 0.6f);
    std::vector<float> ancho(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) ancho[size_t(i)] = painel::AnchoTexto(nombres[size_t(i)], font);
    int a = activa, b = activa;
    float total = ancho[size_t(activa)];
    auto cabe = [&](int na, int nb, float t) {
      return t + (na > 0 ? puntos : 0.0f) + (nb < n - 1 ? puntos : 0.0f) <= hueco;
    };
    for (bool crece = true; crece;) {
      crece = false;
      if (b + 1 < n && cabe(a, b + 1, total + sep + ancho[size_t(b + 1)])) {
        total += sep + ancho[size_t(++b)];
        crece = true;
      }
      if (a > 0 && cabe(a - 1, b, total + sep + ancho[size_t(a - 1)])) {
        total += sep + ancho[size_t(--a)];
        crece = true;
      }
    }
    const float lleno = total + (a > 0 ? puntos : 0.0f) + (b < n - 1 ? puntos : 0.0f);
    float x = ox + hint_w + font * 0.6f + std::max(0.0f, (hueco - lleno) * 0.5f);
    const float ty = oy + (th - font) * 0.5f;
    if (a > 0) x += l.Texto(x, ty, "...", font, kTextoTenue) + sep;
    for (int i = a; i <= b; ++i) {
      if (i > a) {
        l.Caja(x + sep * 0.5f - 1.0f * s, oy + th * 0.22f, 2.0f * s, th * 0.56f, kTenue);
        x += sep;
      }
      const float tw = ancho[size_t(i)];
      if (i == activa) l.Caja(x - tpad, oy + th * 0.1f, tw + 2.0f * tpad, th * 0.8f, kAcento, 6.0f * s);
      l.Texto(x, ty, nombres[size_t(i)], font, i == activa ? kNegro : kTexto);
      x += tw;
    }
    if (b < n - 1) l.Texto(x + sep, ty, "...", font, kTextoTenue);
    l.Caja(ox - 4.0f * s, oy + th + 2.0f * s, cw + 8.0f * s, 4.0f * s, kAcento);
  }

  // The selected row's bar (or the thin line under an unselected one).
  void FondoFila(float y, float alto, bool elegida) {
    if (elegida) {
      l.Caja(ox, y + 2.0f * s, cw, alto - 4.0f * s, kOscuro, 6.0f * s);
      l.Caja(ox, y + 2.0f * s, 5.0f * s, alto - 4.0f * s, kAcento, 2.0f * s);
    } else {
      l.Caja(ox + rpad, y + alto - 1.0f * s, cw - 2.0f * rpad, 1.0f * s, ConAlfa(kTenue, 0.35f));
    }
  }

  // A list of name / value rows; the chosen one near the middle when the list scrolls. A thin bar on the right shows
  // where the window is when not every row fits.
  void Filas(const std::vector<FilaVista>& filas, int sel) {
    const int total = int(filas.size());
    const int visibles = std::max(1, int(lista_h / row_h + 0.01f));
    const int primera = InicioVentana(sel, total, visibles);
    const float value_x = cw * 0.52f, value_w = cw - value_x - rpad, arrow_w = font * 1.6f;
    for (int i = primera; i < total && i < primera + visibles; ++i) {
      const FilaVista& f = filas[size_t(i)];
      const bool es = i == sel;
      const float y = lista_y + float(i - primera) * row_h;
      FondoFila(y, row_h, es);
      const float ty = y + (row_h - font) * 0.5f;
      const float nombre_w = f.valor.empty() ? cw - rpad * 3.0f : value_x - rpad * 2.6f;
      const float lw = l.Texto(ox + rpad * 1.6f, ty, Cortar(f.nombre, font, nombre_w), font, es ? kTexto : kTextoTenue);
      if (f.reinicio) l.Texto(ox + rpad * 1.6f + lw + font * 0.15f, ty, "*", font, kAcento);
      if (f.valor.empty()) continue;
      const std::string valor = Cortar(f.valor, font, value_w - 2.0f * arrow_w);
      const float vw = painel::AnchoTexto(valor, font);
      const float vx = ox + value_x + (value_w - vw) * 0.5f;
      l.Texto(vx, ty, valor, font, f.pendiente ? kPendiente : (es ? kAcento : kTexto));
      if (es) {
        const float cy = y + row_h * 0.5f, h = font * 0.32f;
        const float lx = ox + value_x + arrow_w * 0.35f, rx = ox + value_x + value_w - arrow_w * 0.35f;
        l.Triangulo(lx, cy, lx + h * 1.3f, cy - h, lx + h * 1.3f, cy + h, kAcento);
        l.Triangulo(rx, cy, rx - h * 1.3f, cy + h, rx - h * 1.3f, cy - h, kAcento);
      }
      if (f.pendiente) {
        const char* tag = "(next start)";
        const float tx = std::min(vx + vw + font * 0.6f, ox + cw - painel::AnchoTexto(tag, small) - rpad * 0.4f);
        l.Texto(tx, ty + (font - small) * 0.7f, tag, small, ConAlfa(kPendiente, 0.85f));
      }
    }
    if (total > visibles) {
      const float bx = ox + cw - 3.0f * s, alto = float(visibles) * row_h;
      l.Caja(bx, lista_y, 3.0f * s, alto, ConAlfa(kTenue, 0.5f), 1.5f * s);
      const float h = alto * float(visibles) / float(total);
      l.Caja(bx, lista_y + (alto - h) * float(primera) / float(total - visibles), 3.0f * s, h, kAcento, 1.5f * s);
    }
  }

  // The footer: the help (sentences, at most kLineasAyuda rows), the "*" note and the buttons; then the picture goes to
  // the presenter, centered.
  void Terminar(std::string_view ayuda, bool nota, const char* teclas, Color color_ayuda = kTextoTenue) {
    const float fy = lista_y + lista_h;
    l.Caja(ox - 4.0f * s, fy + font * 0.2f - 1.0f * s, cw + 8.0f * s, 2.0f * s, kTenue);
    auto lineas = Envolver(ayuda, small, cw - font * 0.6f);
    if (lineas.size() > size_t(kLineasAyuda)) {
      lineas.resize(size_t(kLineasAyuda));
      lineas.back() = Cortar(lineas.back() + " ...", small, cw - font * 0.6f - painel::AnchoTexto("...", small)) + "...";
    }
    float y = fy + font * 0.45f;
    for (const std::string& ln : lineas) {
      l.Texto(ox + font * 0.3f, y, ln, small, color_ayuda);
      y += linea;
    }
    const float teclas_y = fy + pie_h - linea + (linea - small) * 0.5f;
    l.Texto(ox + cw - painel::AnchoTexto(teclas, small) - font * 0.3f, teclas_y, teclas, small, kTextoTenue);
    if (nota) l.Texto(ox + font * 0.3f, teclas_y, kNota, small, kAcento);
    rex::ui::FijarPainel(l.Rgba(), uint32_t(win_w), uint32_t(win_h), int32_t((float(W) - win_w) * 0.5f),
                         int32_t((float(H) - win_h) * 0.5f));
  }

  uint32_t W, H;
  Lienzo l;
  float s = 1, font = 22, small = 18, linea = 23, row_h = 38, win_w = 0, win_h = 0, ox = 0, oy = 0, cw = 0, rpad = 0,
        tabs_h = 0, pie_h = 0, lista_y = 0, lista_h = 0;
};

// The screen the panel is laid on (720p before the first presented frame).
std::pair<uint32_t, uint32_t> Pantalla() {
  uint32_t w = 1280, h = 720;
  if (!rex::ui::TamanoPantalla(w, h) || !w || !h) {
    w = 1280;
    h = 720;
  }
  if (!painel::FuenteLista()) REXLOG_WARN("[xmow menu] no console font: the menu has no text");
  return {w, h};
}

// 0.1.39: the SETTINGS tab (first tab, Lost Planet 3's order). The tab bar and the marquee are drawn by MenuUnico.
class MenuRapido {
 public:
  // Once, at Instalar: the rows whose cvar exists in this build.
  void Preparar() {
    filas_.clear();
    // 0.1.39: LP3's Settings order. Language, frame cap, resolutions (per mode: internal then output; the single dynamic
    // switch right after the handheld pair), rumble / layout / mute, graphics, overlays, boosts, then the restore rows.
    if (Existe("language")) filas_.push_back({kIdioma, nullptr});
    Opcion("xmow_vblank_hz");
    if (Existe("xmow_escala_interna")) filas_.push_back({kInternaPortatil, nullptr});
    if (Existe("xmow_portatil_resolucao_saida")) filas_.push_back({kSalidaPortatil, nullptr});
    Opcion("xmow_resolucao_dinamica");  // one switch for both modes: shown once, after the handheld pair
    if (Existe("xmow_dock_escala_interna")) filas_.push_back({kInternaBase, nullptr});
    if (Existe("xmow_resolucao_saida")) filas_.push_back({kSalidaBase, nullptr});
    Opcion("input_vibracion_fuerza");  // 1.0.2: one RUMBLE row (OFF/25-100%)
    Opcion("input_xbox_layout");  // moved from CONTROLS
    if (Existe("audio_mute")) filas_.push_back({kSilencio, nullptr});
    if (Existe("xmow_ampliador")) filas_.push_back({kAmpliador, nullptr});
    if (Existe("xmow_nitidez")) filas_.push_back({kNitidez, nullptr});
    Opcion("xmow_sombras");
    Opcion("xmow_detalle");        // moved from GRAPHICS
    Opcion("xmow_detalhe_malha");  // moved from GRAPHICS
    Opcion("xmow_distancia_corte");
    Opcion("xmow_corte_pequenos");
    Opcion("xmow_iluminacao");
    if (Existe("xmow_niebla_altura")) filas_.push_back({kNiebla, nullptr});
    if (Existe("switch_contador_fps")) filas_.push_back({kFps, nullptr});
    if (Existe("switch_aviso_shaders")) filas_.push_back({kAvisoShaders, nullptr});
    if (Existe("xmow_gpu_boost")) filas_.push_back({kBoost, nullptr});
    Opcion("xmow_gpu_boost_ram1600");
    if (Existe("xmow_cpu_mhz")) filas_.push_back({kCpuReloj, nullptr});
    if (Existe("xmow_gpu_boost_teto")) filas_.push_back({kGpuTetoFila, nullptr});
    filas_.push_back({kRestaurar, nullptr});
    filas_.push_back({kFabrica, nullptr});
  }

  // Each time the tab is entered: no restore confirmation pending, the row it had.
  void Abrir() {
    confirmar_ = -1;
    aviso_.clear();
    fila_ = std::clamp(fila_, 0, Total() - 1);
  }

  int Seleccion() const { return fila_; }
  int Total() const { return int(filas_.size()); }

  // The selected row is a restart row ("*"): the footer says so.
  bool FilaReinicio() const {
    const Item& item = ItemActual();
    return item.tipo == kIdioma || (item.tipo == kOpcion && item.opcion->restart);
  }

  // `pulsados` = buttons newly pressed at this poll. Always true (there is no close row any more: + closes and saves).
  bool Pulsar(uint64_t pulsados) {
    const bool confirmado = confirmar_ == int(Actual()) && pulsados == kBotonA;  // exactly A, nothing else
    confirmar_ = -1;  // any press cancels a pending confirmation
    aviso_.clear();
    if (pulsados & kArriba) fila_ = Siguiente(fila_, Total(), -1);
    if (pulsados & kAbajo) fila_ = Siguiente(fila_, Total(), 1);
    if (pulsados & (kBotonA | kIzquierda | kDerecha)) {
      if (Actual() == kRestaurar || Actual() == kFabrica) {
        if (pulsados & kBotonA) {
          if (confirmado) {
            const bool fabrica = Actual() == kFabrica;
            const bool ok = RestaurarTodo(fabrica);
            XMOW_LOG_CONTEXTO("[xmow menu] {} restored{}", fabrica ? "factory settings" : "defaults",
                              ok ? "" : " - SAVE FAILED");
            aviso_ = ok ? (fabrica ? "FACTORY SETTINGS RESTORED AND SAVED. * ROWS APPLY AFTER A RESTART."
                                   : "DEFAULTS RESTORED AND SAVED. * ROWS APPLY AFTER A RESTART.")
                        : kAvisoFallo;
          } else {
            confirmar_ = int(Actual());
          }
        }
      } else {
        Cambiar(pulsados & kIzquierda ? -1 : 1);
      }
    }
    return true;
  }

 private:
  // kOpcion = a generic row that edits one AdvancedOption of kMainOptions (label, help, choices, restart from the table).
  enum Fila {
    kInternaPortatil, kSalidaPortatil, kInternaBase, kSalidaBase, kAmpliador, kNitidez, kBoost, kCpuReloj, kGpuTetoFila,
    kNiebla, kFps, kAvisoShaders, kSilencio, kIdioma, kOpcion, kRestaurar, kFabrica
  };
  struct Item {
    Fila tipo;
    const AdvancedOption* opcion;  // kOpcion only
  };

  // Adds the generic row of a kMainOptions entry when its cvar exists in this build.
  void Opcion(const char* cvar) {
    if (!Existe(cvar)) return;
    for (const AdvancedOption& o : kMainOptions) {
      if (std::string_view(o.cvar) == cvar) {
        filas_.push_back({kOpcion, &o});
        return;
      }
    }
  }

  const Item& ItemActual() const { return filas_[size_t(fila_)]; }
  Fila Actual() const { return ItemActual().tipo; }

  // 0.1.39: both modes have their own rows. `base` = docked. EnBase() (the SDK's single docked check) only says which
  // mode the console is in now.
  static std::span<const int> Salidas(bool base) {
    return base ? std::span<const int>(kSalidasBase) : std::span<const int>(kSalidasPortatil);
  }
  static const char* CvarSalida(bool base) { return base ? "xmow_resolucao_saida" : "xmow_portatil_resolucao_saida"; }
  // Added to the help of the resolution rows.
  static const char* AyudaModo(bool base) {
    if (EnBase() == base) return " THE CONSOLE IS IN THIS MODE NOW.";
    return base ? " USED AUTOMATICALLY WHEN THE CONSOLE IS DOCKED." : " USED AUTOMATICALLY WHEN THE CONSOLE IS HANDHELD.";
  }
  // The output height in use: a value that is not valid for the mode is the mode's native size (as the SDK does:
  // 1080 docked, 720 handheld).
  static int AlturaSalida(bool base) {
    const auto lista = Salidas(base);
    const int valor = Numero(CvarSalida(base));
    return std::ranges::find(lista, valor) == lista.end() ? (base ? kNativaBase : kNativaPortatil) : valor;
  }
  // The experimental size of a mode (docked 1440, handheld 1080).
  static bool SalidaExperimental(bool base, int altura) { return altura == (base ? 1440 : 1080); }
  static bool SalidaRecusada(bool base) {
#if defined(__SWITCH__)
    return (base ? rex::ui::g_saida_1440_recusada : rex::ui::g_saida_1080_recusada).load(std::memory_order_relaxed);
#else
    (void)base;
    return false;
#endif
  }
  // The row's value text: the size, plus "(EXPERIMENTAL)" for the experimental one, or "(REFUSED, 1080)" / "(REFUSED, 720)"
  // once the system refused it (the SDK is then at the native size).
  static std::string EtiquetaSalida(bool base, int altura) {
    std::string texto = Resolucion(altura);
    if (SalidaExperimental(base, altura)) {
      texto += SalidaRecusada(base) ? (base ? " (REFUSED, 1080)" : " (REFUSED, 720)") : " (EXPERIMENTAL)";
    }
    return texto;
  }
  // 16:9 with the width rounded up to even, as window_switch.cpp sizes the swapchain (480 -> 854X480).
  static std::string Resolucion(int altura) { return fmt::format("{}X{}", (altura * 16 / 9 + 1) / 2 * 2, altura); }
  static const char* SiNo(bool v) { return v ? "ON" : "OFF"; }
  // "LABEL: VALUE" for the rows drawn here. 44 columns with the "> " cursor: " RES" is dropped from the label when the
  // line would not fit (HANDHELD OUTPUT RES -> HANDHELD OUTPUT with "(EXPERIMENTAL)").
  static std::string Etiq(std::string rotulo, const std::string& valor) {
    return rotulo + ": " + valor;  // 1.0.2: the panel cuts a long value with "..."
  }
  // The label of a cvar's value in a choice list (the raw value when it is not in the list).
  static std::string Eleccion(std::span<const SettingChoice> lista, const char* cvar) {
    const std::string valor = Valor(cvar);
    for (const SettingChoice& c : lista) {
      if (MismoValor(c.value, valor)) return std::string(c.label);
    }
    return valor;
  }
  // The next value of a choice list (the first one when the current value is not in it).
  static std::string SiguienteEleccion(std::span<const SettingChoice> lista, const char* cvar, int direccion) {
    const std::string valor = Valor(cvar);
    for (size_t i = 0; i < lista.size(); ++i) {
      if (MismoValor(lista[i].value, valor)) {
        return std::string(lista[size_t(Siguiente(int(i), int(lista.size()), direccion))].value);
      }
    }
    return std::string(lista.front().value);
  }
  // 2639 in xmow_omitir_ps (a config of 0.1.18 or older, or SKIPPED SHADERS = FOG) leaves the fog out whatever
  // xmow_niebla_altura says: shown as NO until this row is changed (which takes 2639 out of the list).
  static bool NieblaEnListaOmitir() {
    const auto lista = LeerNumeros(Valor("xmow_omitir_ps"));
    return std::ranges::find(lista, kShaderNiebla) != lista.end();
  }
  // 0.1.35: the size the automatic handheld resolution is at now, as the list's label (before the first clock read: the
  // manual value, which is what the game uses until then).
  static std::string EtiquetaAutoAhora() {
    int escala = int(xmow::resolucao::EscalaAutoAtual());
    if (escala == 0) escala = Numero("xmow_escala_interna");
    const std::string texto = std::to_string(escala);
    for (const SettingChoice& c : kInternalScale) {
      if (MismoValor(c.value, texto)) return std::string(c.label);
    }
    return texto + "%";
  }
  // 0.1.35: another clock tool (sys-clk / HorizonOC) made CPU CLOCK pause itself.
  static bool CpuPausado() {
#if defined(__SWITCH__)
    return xmow::cpu_clock::Pausado();
#else
    return false;
#endif
  }
  // 0.1.35c: the CPU is held at the boost ceiling right now.
  static bool CpuActivo() {
#if defined(__SWITCH__)
    return xmow::cpu_clock::Activo();
#else
    return false;
#endif
  }
  // 0.1.35e: the GPU boost state (held at the ceiling / paused by another clock tool).
  static bool GpuPausado() {
#if defined(__SWITCH__)
    return xmow::cpu_clock::GpuPausado();
#else
    return false;
#endif
  }
  static bool GpuActivo() {
#if defined(__SWITCH__)
    return xmow::cpu_clock::GpuActivo();
#else
    return false;
#endif
  }
  static std::string EstadoNiebla() {
    return NieblaEnListaOmitir() ? "NO (SKIPPED SHADERS)" : Eleccion(kHeightFog, "xmow_niebla_altura");
  }

  std::string Linea(const Item& item) const {
    switch (item.tipo) {
      case kOpcion: return LineaOpcion(*item.opcion);
      // xmow_escala_interna is live (xmow_resolucao_interna.cpp applies it at the next game frame); xmow_sombras is latched at start (0.1.22).
      case kInternaPortatil:
        // 0.1.35: with AUTO on: "AUTO (NOW 960X540)", the tier the GPU clock picked (the manual value until the first clock read).
        if (Existe("xmow_escala_auto") && Cierto("xmow_escala_auto")) {
          return Etiq("HANDHELD INTERNAL RES", "AUTO (NOW " + EtiquetaAutoAhora() + ")");
        }
        return Etiq("HANDHELD INTERNAL RES", Eleccion(kInternalScale, "xmow_escala_interna"));
      case kInternaBase: return Etiq("DOCKED INTERNAL RES", Eleccion(kInternalScale, "xmow_dock_escala_interna"));
      case kSalidaPortatil: return Etiq("HANDHELD OUTPUT RES", EtiquetaSalida(false, AlturaSalida(false)));
      case kSalidaBase: return Etiq("DOCKED OUTPUT RES", EtiquetaSalida(true, AlturaSalida(true)));
      case kAmpliador: return "UPSCALER: " + Eleccion(kUpscaler, "xmow_ampliador");
      case kNitidez: return "SHARPNESS: " + Eleccion(kSharpness, "xmow_nitidez");
      case kBoost:
        return std::string("OFFICIAL GPU BOOST: ") + SiNo(Cierto("xmow_gpu_boost")) + (EnBase() ? " (HANDHELD ONLY)" : "");
      case kCpuReloj: {
        // 0.1.35: paused = another clock tool (sys-clk / HorizonOC) sets the CPU, the port leaves it alone.
        const std::string valor = Valor("xmow_cpu_mhz");
        if (valor != "0" && CpuPausado()) return "CPU BOOST: " + valor + " (PAUSED: ANOTHER TOOL)";
        // 0.1.35c: the value is a ceiling; "(ACTIVE)" while the CPU is held at it.
        return "CPU BOOST: " + Eleccion(kCpuMhz, "xmow_cpu_mhz") + (valor != "0" && CpuActivo() ? " (ACTIVE)" : "");
      }
      case kGpuTetoFila: {
        const std::string valor = Valor("xmow_gpu_boost_teto");
        if (valor != "0" && GpuPausado()) return "GPU BOOST: " + valor + " (PAUSED: ANOTHER TOOL)";
        return "GPU BOOST: " + Eleccion(kGpuTeto, "xmow_gpu_boost_teto") + (valor != "0" && GpuActivo() ? " (ACTIVE)" : "");
      }
      case kNiebla: return "HEIGHT FOG: " + EstadoNiebla();
      case kFps: return std::string("FPS COUNTER: ") + SiNo(Cierto("switch_contador_fps"));
      case kAvisoShaders: return std::string("SHADER COMPILE NOTICE: ") + SiNo(Cierto("switch_aviso_shaders"));
      case kSilencio: return std::string("MUTE AUDIO: ") + SiNo(Cierto("audio_mute"));
      case kIdioma:
        // "*" = restart row; NEXT START while the chosen value differs from the running one.
        return "LANGUAGE*: " + Eleccion(kLanguage, "language") + (PendienteDeReinicio("language") ? " (NEXT START)" : "");
      case kRestaurar: return confirmar_ == int(kRestaurar) ? "PRESS A AGAIN TO CONFIRM" : "RESTORE DEFAULTS";
      case kFabrica: return confirmar_ == int(kFabrica) ? "PRESS A AGAIN TO CONFIRM" : "FACTORY SETTINGS";
    }
    return {};
  }

 public:

  // Marquee text of the selected row (adapted from modelo-menu-port/textos-ajuda.md).
  std::string Ayuda() const {
    if (!aviso_.empty()) return aviso_;
    switch (Actual()) {
      case kOpcion: return AyudaOpcion(*ItemActual().opcion);
      case kInternaPortatil:
      case kInternaBase: {
        const bool base = Actual() == kInternaBase;
        return std::string("SIZE THE GAME DRAWS THE 3D VIEW AT, THEN THE GAME STRETCHES IT TO 1280X720. HUD AND TEXT STAY "
                           "AT 720. LOWER IS FASTER AND SOFTER. APPLIES AT ONCE.") +
               AyudaModo(base) +
               std::string(!base && Existe("xmow_escala_auto")
                               ? " THE LAST VALUE, AUTO, PICKS 960X540 OR 1280X720 BY THE GPU CLOCK (600 MHZ OR MORE = 720)."
                               : "");
      }
      case kSalidaPortatil:
      case kSalidaBase: {
        const bool base = Actual() == kSalidaBase;
        std::string ayuda =
            base ? "SIZE OF THE IMAGE SENT TO THE SCREEN, SEPARATE FROM INTERNAL. IF IT IS BIGGER THAN "
                   "INTERNAL IT IS STRETCHED. DOCKED 1080P LOOKS BEST."
                 : "SIZE OF THE IMAGE SENT TO THE SCREEN, SEPARATE FROM INTERNAL. IF IT IS BIGGER THAN "
                   "INTERNAL IT IS STRETCHED. HANDHELD 720P IS NATIVE.";
        if (SalidaExperimental(base, AlturaSalida(base))) {
          ayuda += base ? " 2560X1440: THE SWITCH SENDS AT MOST 1080P TO THE TV: THE SYSTEM SCALES IT DOWN "
                          "(SUPERSAMPLING). FALLS BACK TO 1080 IF REFUSED."
                        : " 1920X1080: THE SCREEN IS 720P: THE SYSTEM SCALES IT DOWN. FALLS BACK TO 720 IF REFUSED.";
        }
        return ayuda + AyudaModo(base);
      }
      case kAmpliador:
        return "OFF: NO EXTRA WORK. BILINEAR: SMOOTH RESIZE. BICUBIC: SHARPER RESIZE. CAS: SHARPENS (ALSO AT THE SAME "
               "SIZE). FSR1: EDGE-AWARE UPSCALE (EASU + RCAS) TO 1080P/1440P. TURN OFF IF FPS DROPS. APPLIES AT ONCE.";
      case kNitidez:
        return "HOW STRONG THE CAS SHARPENING IS (UPSCALER CAS, OR FSR1 WHEN IT FALLS BACK TO CAS). 0 = A PLAIN SMOOTH "
               "RESIZE. APPLIES AT ONCE.";
      case kBoost:
        return "HANDHELD ONLY. ASKS THE SYSTEM FOR ITS OFFICIAL 460 MHZ GPU MODE. DOES NOTHING DOCKED. NO OVERCLOCK. "
               "ON BY DEFAULT. APPLIES AT ONCE.";
      case kCpuReloj: return std::string(kAyudaCpuMhz);
      case kGpuTetoFila: return std::string(kAyudaGpuTeto);
      case kNiebla:
        return "THE GAME'S HEIGHT FOG, A FULL SCREEN PASS. AUTO DRAWS IT EVERYWHERE, THE MAIN MENU TOO (ITS BLUE "
               "WATER LOOK). YES = ALWAYS. NO = OFF IN GAMEPLAY ONLY, A LITTLE FASTER; THE TITLE AND MENUS KEEP IT. "
               "APPLIES AT ONCE.";
      case kFps:
        return "SHOWS THE FPS AND THE WORST FRAME GAP AT THE TOP LEFT. HANDY TO TEST SETTINGS, TURN OFF TO PLAY.";
      case kAvisoShaders:
        return "WHILE THE GAME COMPILES NEW SHADERS (THE CAUSE OF A SHORT STUTTER) THE TOP LEFT SAYS SO. PRESS START TO "
               "PAUSE AND WAIT: PAUSED, THE COMPILE ENDS FASTER, AND IT SAYS DONE WHEN YOU CAN RESUME. WORKS WITH THE FPS "
               "COUNTER OFF. ON BY DEFAULT.";
      case kSilencio: return "TURNS ALL SOUND OFF.";
      case kIdioma: return std::string(kAyudaLanguage);
      case kRestaurar:
        return confirmar_ == int(kRestaurar)
                   ? "PRESS A AGAIN TO CONFIRM. ANY OTHER KEY CANCELS."
                   : std::string("RESETS EVERY SETTING OF THE MENU TO YOUR DEFAULTS, THEN SAVES: ") +
                         (PadraoCarregado() ? "THE VALUES OF XMOW PADRAO.TOML BESIDE THE NRO."
                                            : "THE BUILT-IN ONES (NO XMOW PADRAO.TOML BESIDE THE NRO).") +
                         " NEEDS A SECOND PRESS OF A.";
      case kFabrica:
        return confirmar_ == int(kFabrica)
                   ? "PRESS A AGAIN TO CONFIRM. ANY OTHER KEY CANCELS."
                   : "RESETS EVERY SETTING OF THE MENU TO THE PORT'S ORIGINAL FACTORY VALUES (NOT YOUR DEFAULTS), THEN "
                     "SAVES. NEEDS A SECOND PRESS OF A.";
    }
    return {};
  }


  // 1.0.2: every row for the panel (name / value / "*" / next start); the restore rows are action rows (no value).
  std::vector<FilaVista> Vista() const {
    std::vector<FilaVista> filas;
    for (const Item& item : filas_) {
      if (item.tipo == kRestaurar || item.tipo == kFabrica) {
        FilaVista f;
        f.nombre = Frase(Linea(item), false);
        if (confirmar_ == int(item.tipo)) f.nombre = "Press A again to confirm";
        filas.push_back(std::move(f));
      } else {
        filas.push_back(SepararLinea(Linea(item)));
      }
    }
    return filas;
  }

 private:
  template <typename Lista>
  static int Ciclo(const Lista& valores, int valor, int direccion) {
    const auto actual = std::ranges::find(valores, valor);
    if (actual == std::ranges::end(valores)) return *std::ranges::begin(valores);
    const int total = int(std::ranges::size(valores));
    return valores[size_t((int(actual - std::ranges::begin(valores)) + total + direccion) % total)];
  }

  void Cambiar(int direccion) {
    auto alternar = [](const char* nombre) { FijarVivo(nombre, Cierto(nombre) ? "false" : "true"); };
    switch (Actual()) {
      case kOpcion: CambiarOpcion(*ItemActual().opcion, direccion, aviso_); break;
      // Live: the game picks the new value up at its next frame; closing the menu writes it to xmow.toml.
      case kInternaPortatil:
        if (Existe("xmow_escala_auto")) {
          // 0.1.35: the fixed values, then AUTO after the last. A fixed value turns AUTO off.
          const bool automatico = Cierto("xmow_escala_auto");
          const int n = int(std::size(kInternalScale));
          int indice = automatico ? n : -1;
          if (!automatico) {
            const std::string valor = Valor("xmow_escala_interna");
            for (int i = 0; i < n; ++i) {
              if (MismoValor(kInternalScale[i].value, valor)) indice = i;
            }
          }
          const int nuevo = indice < 0 ? 0 : (indice + n + 1 + direccion) % (n + 1);  // a value not in the list: the first
          if (nuevo == n) {
            FijarVivo("xmow_escala_auto", "true");
          } else {
            if (automatico) FijarVivo("xmow_escala_auto", "false");
            FijarVivo("xmow_escala_interna", std::string(kInternalScale[nuevo].value));
          }
          break;
        }
        FijarVivo("xmow_escala_interna", SiguienteEleccion(kInternalScale, "xmow_escala_interna", direccion));
        break;
      case kInternaBase:
        FijarVivo("xmow_dock_escala_interna", SiguienteEleccion(kInternalScale, "xmow_dock_escala_interna", direccion));
        break;
      case kSalidaPortatil:
        FijarVivo(CvarSalida(false), std::to_string(Ciclo(Salidas(false), AlturaSalida(false), direccion)));
        break;
      case kSalidaBase:
        FijarVivo(CvarSalida(true), std::to_string(Ciclo(Salidas(true), AlturaSalida(true), direccion)));
        break;
      case kAmpliador: FijarVivo("xmow_ampliador", SiguienteEleccion(kUpscaler, "xmow_ampliador", direccion)); break;
      case kNitidez: FijarVivo("xmow_nitidez", SiguienteEleccion(kSharpness, "xmow_nitidez", direccion)); break;
      case kBoost: alternar("xmow_gpu_boost"); break;
      case kCpuReloj: FijarVivo("xmow_cpu_mhz", SiguienteEleccion(kCpuMhz, "xmow_cpu_mhz", direccion)); break;  // 0.1.35
      case kGpuTetoFila: FijarVivo("xmow_gpu_boost_teto", SiguienteEleccion(kGpuTeto, "xmow_gpu_boost_teto", direccion)); break;  // 0.1.35e
      case kNiebla: {
        // AUTO / YES / NO in xmow_niebla_altura (gow2_gpu.cpp reads it at each fog draw: live). A 2639 left in
        // xmow_omitir_ps (0.1.18's HEIGHT FOG: NO) is taken out first, the other numbers in the list stay; that
        // first press goes to AUTO (the default), and from then on the row rules alone.
        auto lista = LeerNumeros(Valor("xmow_omitir_ps"));
        const auto it = std::ranges::find(lista, kShaderNiebla);
        if (it != lista.end()) {
          lista.erase(it);
          std::string texto;
          for (const uint32_t n : lista) texto += (texto.empty() ? "" : ",") + std::to_string(n);
          FijarVivo("xmow_omitir_ps", texto);  // gow2_gpu.cpp re-reads the list on change (live)
          FijarVivo("xmow_niebla_altura", "0");
        } else {
          FijarVivo("xmow_niebla_altura", SiguienteEleccion(kHeightFog, "xmow_niebla_altura", direccion));
        }
        break;
      }
      case kFps: alternar("switch_contador_fps"); break;
      case kAvisoShaders: alternar("switch_aviso_shaders"); break;
      case kSilencio: alternar("audio_mute"); break;
      // 0.1.34f: read once at start (the game asks for its language at boot): kept until the menu closes, applies after a restart.
      case kIdioma: FijarReinicio("language", SiguienteEleccion(kLanguage, "language", direccion)); break;
      default: break;
    }
  }

  std::vector<Item> filas_;
  int fila_ = 0;
  int confirmar_ = -1;  // the Fila (as int) whose restore is waiting for the second A, -1 none
  std::string aviso_;   // replaces the help until the next press (restore done, save failed)
};

// =====================================================================================================================
// Achievements tab (second tab), modelo-menu-port/codigo/conquistas.h: 6 per page, A opens the detail card, B goes back.
// Everything is read at run time from the game's own XDBF (kernel_state()->title_xdbf(), loaded into the achievement
// manager by KernelState::LoadAchievementsData); the icons are the XDBF's PNGs, nothing is shipped.
// =====================================================================================================================

// The achievement's image from the game's XDBF (in the user's own XEX), decoded once and shared with the unlock toast.
// Null when it has none (the text-only layout). Only with the game's module loaded (title_xdbf() requires it): from a
// non-empty catalog or from an unlock event.
rex::ui::IconoCompartido Icono(uint32_t image_id, uint32_t lado_maximo = 32) {
  static std::mutex candado;
  static std::vector<std::tuple<uint32_t, uint32_t, rex::ui::IconoCompartido>> cache;
  if (!image_id) return nullptr;
  std::lock_guard cerrojo(candado);
  for (const auto& [id, lado, icono] : cache) {
    if (id == image_id && lado == lado_maximo) return icono;
  }
  rex::system::KernelState* kernel = rex::system::kernel_state();
  if (!kernel) return nullptr;
  rex::ui::IconoCompartido icono;
  const auto db = kernel->title_xdbf();
  if (db.is_valid()) {
    const auto bloque = db.GetEntry(rex::system::util::XdbfSection::kImage, image_id);
    if (bloque) icono = rex::ui::DecodificarIcono(image_id, bloque.buffer, bloque.size, lado_maximo);
  }
  if (!icono) REXLOG_INFO("[xmow menu] achievement without icon (image {}): text only", image_id);
  cache.emplace_back(image_id, lado_maximo, icono);  // a failure is remembered too
  return icono;
}

class MenuConquistas {
 public:
  // Entering the tab: on the list (never straight on a detail card).
  void Reiniciar() { detalle_ = false; }

  // B: the detail card back to the list (true: consumed); false when already on the list (the menu closes).
  bool Atras() {
    if (!detalle_) return false;
    detalle_ = false;
    return true;
  }

  // 1.0.2: drawn in the panel (Marco: the window and the tabs are already there). The list (summary, progress bar, rows
  // with the icon, name, score and description; left / right = a page) or the detail card (left / right = the previous /
  // next achievement, B = back to the list).
  void Mostrar(rex::system::AchievementManager& gerente, Marco& m, uint64_t pulsados = 0) {
    const auto catalogo = gerente.ListAchievements();
    Lienzo& l = m.l;
    const float s = m.s, font = m.font, small = m.small;
    if (catalogo.empty()) {
      detalle_ = false;
      l.Texto(m.ox + m.rpad * 1.6f, m.lista_y + (m.row_h - font) * 0.5f, "No achievements loaded", font, kTextoTenue);
      m.Terminar({}, false, kTeclas);
      return;
    }
    const int total = int(catalogo.size());
    const float resumen_h = font * 2.2f;
    const float arow = font * 2.9f;
    const int por_pagina = std::max(1, int((m.lista_h - resumen_h) / arow + 0.01f));
    std::string ayuda;
    if (detalle_) {
      int pasos = 0;
      if (pulsados & kIzquierda) pasos = -1;
      if (pulsados & kDerecha) pasos = 1;
      fila_ = std::clamp(fila_ + pasos, 0, total - 1);
    } else {
      int pasos = 0;
      if (pulsados & kArriba) pasos = -1;
      if (pulsados & kAbajo) pasos = 1;
      if (pulsados & kIzquierda) pasos = -por_pagina;
      if (pulsados & kDerecha) pasos = por_pagina;
      fila_ = std::clamp(fila_ + pasos, 0, total - 1);
      if (pulsados & kBotonA) detalle_ = true;
    }
    if (detalle_) {
      const auto& item = catalogo[size_t(fila_)];
      const bool tiene = gerente.IsUnlocked(item.id);
      const float x = m.ox + m.rpad * 1.6f;
      float y = m.lista_y + font * 0.5f;
      l.Texto(x, y, fmt::format("Achievement {} of {}", fila_ + 1, total), small, kTextoTenue);
      y += small * 1.8f;
      const float lado = std::min(96.0f * s, m.lista_h * 0.45f);
      if (rex::ui::IconoCompartido icono = Icono(item.image_id, 96)) {
        l.Imagen(x, y, lado, icono->rgba, int(icono->ancho), int(icono->alto), !tiene);
      } else {
        l.Borde(x, y, lado, lado, kTenue, 2.0f * s, 6.0f * s);
      }
      const float tx = x + lado + font;
      const float tw = m.ox + m.cw - m.rpad - tx;
      const float grande = std::round(font * 1.25f);
      float ty = y;
      for (const std::string& ln : Envolver(item.label, grande, tw)) {
        l.Texto(tx, ty, ln, grande, tiene ? kTexto : kTextoTenue);
        ty += grande * 1.3f;
      }
      ty += font * 0.3f;
      const float ew = l.Texto(tx, ty, tiene ? "Unlocked" : "Locked", font, tiene ? kAcento : kTextoTenue);
      l.Texto(tx + ew + font, ty, fmt::format("{} G", item.gamerscore), font, tiene ? kTexto : kTextoTenue);
      y = std::max(y + lado, ty + font) + font;
      const std::string_view descripcion = tiene ? item.description : item.unachieved_description;
      for (const std::string& ln : Envolver(descripcion, font, m.cw - 2.0f * m.rpad * 1.6f)) {
        if (y + font > m.lista_y + m.lista_h) break;
        l.Texto(x, y, ln, font, tiene ? kTexto : kTextoTenue);
        y += font * 1.35f;
      }
      m.Terminar({}, false, kTeclasFicha);
      return;
    }
    // The summary and the progress bar.
    int ganadas = 0;
    uint32_t puntos = 0, maximo = 0;
    for (const auto& item : catalogo) {
      maximo += item.gamerscore;
      if (gerente.IsUnlocked(item.id)) {
        ++ganadas;
        puntos += item.gamerscore;
      }
    }
    const float x = m.ox + m.rpad * 1.6f;
    const float sy = m.lista_y + (resumen_h - font) * 0.35f;
    const float rw = l.Texto(x, sy, fmt::format("{} of {} unlocked", ganadas, total), font, kTexto);
    const std::string g = fmt::format("{} / {} G", puntos, maximo);
    const float gw = painel::AnchoTexto(g, font);
    l.Texto(m.ox + m.cw - m.rpad - gw, sy, g, font, kAcento);
    const float bx = x + rw + font, bw = m.ox + m.cw - m.rpad - gw - font - bx;
    if (bw > font * 2.0f) {
      const float by = sy + font * 0.35f, bh = font * 0.35f;
      l.Caja(bx, by, bw, bh, ConAlfa(kTenue, 0.5f), bh * 0.5f);
      if (ganadas > 0) l.Caja(bx, by, bw * float(ganadas) / float(total), bh, kAcento, bh * 0.5f);
    }
    // The page of rows.
    const int inicio = fila_ / por_pagina * por_pagina;
    for (int i = inicio; i < std::min(inicio + por_pagina, total); ++i) {
      const auto& item = catalogo[size_t(i)];
      const bool tiene = gerente.IsUnlocked(item.id);
      const bool es = i == fila_;
      const float y = m.lista_y + resumen_h + float(i - inicio) * arow;
      m.FondoFila(y, arow, es);
      const float lado = arow * 0.72f;
      const float ix = m.ox + m.rpad * 1.6f, iy = y + (arow - lado) * 0.5f;
      if (rex::ui::IconoCompartido icono = Icono(item.image_id)) {
        l.Imagen(ix, iy, lado, icono->rgba, int(icono->ancho), int(icono->alto), !tiene);
      } else {
        l.Borde(ix, iy, lado, lado, kTenue, 2.0f * s, 4.0f * s);
      }
      const float tx = ix + lado + font * 0.7f;
      const std::string pts = fmt::format("{} G", item.gamerscore);
      const float pw = painel::AnchoTexto(pts, font);
      const float px = m.ox + m.cw - m.rpad - pw;
      l.Texto(px, y + arow * 0.16f, pts, font, tiene ? kAcento : kTextoTenue);
      l.Texto(tx, y + arow * 0.16f, Cortar(item.label, font, px - tx - font), font,
              tiene ? kTexto : (es ? kTexto : kTextoTenue));
      const std::string_view descripcion = tiene ? item.description : item.unachieved_description;
      l.Texto(tx, y + arow * 0.16f + font * 1.25f, Cortar(std::string(descripcion), small, m.ox + m.cw - m.rpad - tx),
              small, kTextoTenue);
    }
    const auto& item = catalogo[size_t(fila_)];
    const std::string_view descripcion = gerente.IsUnlocked(item.id) ? item.description : item.unachieved_description;
    ayuda = fmt::format("{} ({}/{})", descripcion.empty() ? std::string_view(item.label) : descripcion, fila_ + 1, total);
    m.Terminar(ayuda, false, kTeclasConquistas);
  }

 private:
  int fila_ = 0;
  bool detalle_ = false;
};

// =====================================================================================================================
// 0.1.39: the single menu. Tabs (L / R, wrapping), each remembers its row. See the file header for the tab list.
// =====================================================================================================================

constexpr char kFilaPruebas[] = "BENCH TESTS >";

enum class TipoPestana { kPrincipal, kOpciones, kConquistas };  // kPrincipal = the SETTINGS tab

struct Pestana {
  TipoPestana tipo = TipoPestana::kOpciones;
  const char* nombre = "";
  const char* ayuda = "";                        // the tab's own help (the marquee right after switching to it)
  std::vector<const AdvancedOption*> opciones;  // kOpciones: the rows whose cvar exists in this build
  bool pruebas = false;                          // the TESTS tab: has the BENCH TESTS row after its options
  int fila = 0;                                  // the row it remembers
};

class MenuUnico {
 public:
  // Once, at Instalar, in the order of the tabs: SETTINGS, ACHIEVEMENTS (with the kernel's manager), CONTROLS, the
  // developer / advanced option tabs that have rows (table order), TESTS (only with xmow_bench.toml).
  void Preparar() {
    pestanas_.clear();
    // 0.1.34s: the developer tab (TESTS: the experiments and the bench list) shows only when the developer file
    // xmow_bench.toml sits beside XMOW.nro. Checked once here; the experiments' cvars keep working from xmow.toml.
    std::error_code ec;
    mostrar_pruebas_ = std::filesystem::exists(ArchivoBench(), ec);
    REXLOG_INFO("[xmow menu] developer tab (TESTS) {}: xmow_bench.toml {}", mostrar_pruebas_ ? "shown" : "hidden",
                mostrar_pruebas_ ? "found" : "not found");
    Pestana principal;
    principal.tipo = TipoPestana::kPrincipal;
    principal.nombre = "SETTINGS";
    const AdvancedCategory* categoria_pruebas = nullptr;
    const AdvancedCategory* categoria_controles = nullptr;
    std::vector<Pestana> avanzadas;  // the developer / advanced tabs, grouped at the end (like LP3's Tests)
    for (const AdvancedCategory& c : kCategories) {
      const std::string_view nombre(c.name);
      if (nombre == "SETTINGS") {
        principal.ayuda = c.help;
        continue;
      }
      if (nombre == "TESTS") {
        categoria_pruebas = &c;
        continue;
      }
      if (nombre == "CONTROLS") {
        categoria_controles = &c;
        continue;
      }
      Pestana p = PestanaDe(c);
      if (!p.opciones.empty()) avanzadas.push_back(std::move(p));
    }
    pestanas_.push_back(std::move(principal));
    if (LosDatos().conquistas) {
      Pestana p;
      p.tipo = TipoPestana::kConquistas;
      p.nombre = "ACHIEVEMENTS";
      pestanas_.push_back(std::move(p));
    }
    if (categoria_controles) {
      Pestana p = PestanaDe(*categoria_controles);
      if (!p.opciones.empty()) pestanas_.push_back(std::move(p));
    }
    for (Pestana& p : avanzadas) pestanas_.push_back(std::move(p));
    if (mostrar_pruebas_ && categoria_pruebas) {
      Pestana p = PestanaDe(*categoria_pruebas);
      p.pruebas = true;
      pestanas_.push_back(std::move(p));
    }
    rapido_.Preparar();
    pestana_ = 0;
  }

  // Opens the menu: always on the SETTINGS tab (never straight on a detail card or the bench list).
  void Abrir() { IrA(0, false); }

  // Switches to a tab; `con_ayuda`: the marquee shows the tab's help until the next press.
  void IrA(int indice, bool con_ayuda) {
    pestana_ = std::clamp(indice, 0, int(pestanas_.size()) - 1);
    en_pruebas_ = false;
    aviso_.clear();
    ayuda_pestana_ = con_ayuda;
    rapido_.Abrir();  // a pending RESTORE DEFAULTS confirmation is cancelled
    conquistas_.Reiniciar();
    Mostrar();
  }

  // B: an achievement's card or the bench list go back first. Returns false when the menu must close.
  bool Atras() {
    const Pestana& p = pestanas_[size_t(pestana_)];
    if (p.tipo == TipoPestana::kConquistas) {
      if (!conquistas_.Atras()) return false;
    } else if (en_pruebas_) {
      en_pruebas_ = false;
    } else {
      return false;
    }
    aviso_.clear();
    Mostrar();
    return true;
  }

  // `pulsados` = buttons newly pressed at this poll. Returns false when the menu must close.
  bool Pulsar(uint64_t pulsados) {
    aviso_.clear();
    const bool ambos = (pulsados & kBotonL) && (pulsados & kBotonR);
    if (!ambos && (pulsados & (kBotonL | kBotonR))) {
      IrA(Siguiente(pestana_, int(pestanas_.size()), pulsados & kBotonL ? -1 : 1), true);
      return true;
    }
    ayuda_pestana_ = false;
    Pestana& p = pestanas_[size_t(pestana_)];
    switch (p.tipo) {
      case TipoPestana::kPrincipal:
        if (!rapido_.Pulsar(pulsados)) return false;
        break;
      case TipoPestana::kConquistas: break;  // Mostrar hands the press to the achievements list
      case TipoPestana::kOpciones:
        if (en_pruebas_) return PulsarPruebas(pulsados);
        PulsarOpciones(p, pulsados);
        break;
    }
    Mostrar(pulsados);
    return true;
  }

 private:
  Pestana PestanaDe(const AdvancedCategory& c) const {
    Pestana p;
    p.tipo = TipoPestana::kOpciones;
    p.nombre = c.name;
    p.ayuda = c.help;
    for (const AdvancedOption& o : c.options) {
      if (Existe(o.cvar)) p.opciones.push_back(&o);
    }
    return p;
  }


  void PulsarOpciones(Pestana& p, uint64_t pulsados) {
    const int cuantas = int(p.opciones.size());
    const int total = cuantas + (p.pruebas ? 1 : 0);  // + BENCH TESTS (TESTS tab); no SAVE row: closing the menu saves
    if (total == 0) return;
    if (pulsados & kArriba) p.fila = Siguiente(p.fila, total, -1);
    if (pulsados & kAbajo) p.fila = Siguiente(p.fila, total, 1);
    if (p.pruebas && p.fila == cuantas) {
      if (pulsados & kBotonA) AbrirPruebas();
    } else if (pulsados & (kBotonA | kIzquierda | kDerecha)) {
      CambiarOpcion(*p.opciones[size_t(p.fila)], pulsados & kIzquierda ? -1 : 1, aviso_);
    }
  }

  // 0.1.34: the bench list, the [[test]] tables of xmow_bench.toml beside the NRO, read when it opens.
  void AbrirPruebas() {
    if (!mostrar_pruebas_) return;
    if (xmow::bench::Activo()) {  // a live test runs (a blocking one keeps the menu closed): A on TESTS stops it
      xmow::bench::Abortar("stopped from the menu");
      aviso_ = "THE RUNNING TEST WAS STOPPED. ITS RESULTS ARE IN THE LOG.";
      return;
    }
    error_pruebas_.clear();
    pruebas_ = xmow::bench::Listar(ArchivoBench(), &ValidarBench, &error_pruebas_);
    en_pruebas_ = true;
    fila_pruebas_ = 0;
  }

  // A starts the selected test and closes the menu (returns false); a test that cannot run says why.
  bool PulsarPruebas(uint64_t pulsados) {
    const int total = int(pruebas_.size());
    if (total > 0 && (pulsados & kArriba)) fila_pruebas_ = Siguiente(fila_pruebas_, total, -1);
    if (total > 0 && (pulsados & kAbajo)) fila_pruebas_ = Siguiente(fila_pruebas_, total, 1);
    if ((pulsados & kBotonA) && total > 0) {
      const xmow::bench::Entrada& p = pruebas_[size_t(fila_pruebas_)];
      std::string error;
      if (!p.error.empty()) {
        aviso_ = TextoMenu("TEST " + std::to_string(p.id) + " CANNOT RUN: " + p.error, 200);
      } else if (xmow::bench::Iniciar(ArchivoBench(), p.id, &ValidarBench, &error)) {
        XMOW_LOG_CONTEXTO("[xmow menu] TESTS: test {} '{}' started (about {:.0f} s; B aborts)", p.id, p.nombre,
                          p.segundos);
        return false;
      } else {
        aviso_ = TextoMenu(error, 200);
        REXLOG_WARN("[xmow menu] TESTS: test {} not started: {}", p.id, error);
      }
    }
    Mostrar();
    return true;
  }

  // 1.0.2: the whole menu drawn in Lost Planet 3's look (Marco): the tabs, then the tab's rows, help and buttons.
  void Mostrar(uint64_t pulsados = 0) {
    const Pestana& p = pestanas_[size_t(pestana_)];
    const auto [w, h] = Pantalla();
    Marco m(w, h);
    std::vector<std::string> nombres;
    nombres.reserve(pestanas_.size());
    for (const Pestana& q : pestanas_) nombres.push_back(Frase(q.nombre, false));
    m.Pestanas(nombres, pestana_);
    if (p.tipo == TipoPestana::kConquistas) {
      rex::system::AchievementManager* gerente = LosDatos().conquistas;
      if (gerente) {
        conquistas_.Mostrar(*gerente, m, pulsados);
      } else {
        m.Terminar({}, false, kTeclas);
      }
      return;
    }
    std::string ayuda;
    bool nota = false;
    const char* teclas = kTeclas;
    if (p.tipo == TipoPestana::kPrincipal) {
      m.Filas(rapido_.Vista(), rapido_.Seleccion());
      nota = rapido_.FilaReinicio();
      ayuda = ayuda_pestana_ ? Frase(p.ayuda, true) : AyudaVista(rapido_.Ayuda());
    } else if (en_pruebas_) {
      teclas = kTeclasPruebas;
      const int total = int(pruebas_.size());
      std::vector<FilaVista> filas;
      for (const xmow::bench::Entrada& e : pruebas_) {
        FilaVista f;
        f.nombre = fmt::format("{}. {}", e.id, e.nombre);
        f.valor = fmt::format("{:.0f} min{}{}", std::max(1.0, std::round(e.segundos / 60.0)), e.vivo ? ", live" : "",
                              e.error.empty() ? "" : " !");
        filas.push_back(std::move(f));
      }
      if (!total) {
        FilaVista f;
        f.nombre = error_pruebas_.empty() ? std::string("No tests in the file") : error_pruebas_;
        filas.push_back(std::move(f));
        ayuda = Frase(kAyudaPruebas, true);
      }
      m.Filas(filas, total ? fila_pruebas_ : -1);
      if (total) {
        const xmow::bench::Entrada& e = pruebas_[size_t(fila_pruebas_)];
        ayuda = e.error.empty() ? (e.ayuda.empty() ? Frase(kAyudaPruebas, true) : e.ayuda) : "Cannot run: " + e.error;
      }
    } else {
      const int cuantas = int(p.opciones.size());
      std::vector<FilaVista> filas;
      for (const AdvancedOption* o : p.opciones) filas.push_back(SepararLinea(LineaOpcion(*o)));
      if (p.pruebas) {
        FilaVista f;
        f.nombre = "Bench tests";
        f.valor = ">";
        filas.push_back(std::move(f));
      }
      const int total = int(filas.size());
      m.Filas(filas, p.fila);
      const bool es_pruebas_fila = p.pruebas && p.fila == cuantas;
      nota = !es_pruebas_fila && total > 0 && p.fila < cuantas && p.opciones[size_t(p.fila)]->restart;
      if (ayuda_pestana_) {
        ayuda = Frase(p.ayuda, true);
      } else if (es_pruebas_fila) {
        ayuda = Frase(kAyudaPruebas, true);
      } else if (total > 0) {
        ayuda = AyudaVista(AyudaOpcion(*p.opciones[size_t(p.fila)]));
      }
    }
    const bool hay_aviso = !aviso_.empty();
    if (hay_aviso) ayuda = Frase(aviso_, true);  // a notice (test stopped, write failed) until the next move
    m.Terminar(ayuda, nota, teclas, hay_aviso ? kPendiente : kTextoTenue);
  }

  std::vector<Pestana> pestanas_;
  MenuRapido rapido_;
  MenuConquistas conquistas_;
  bool mostrar_pruebas_ = false;  // 0.1.34s: xmow_bench.toml found beside the NRO (set in Preparar)
  bool en_pruebas_ = false;       // the bench list (opened from the BENCH TESTS row) is showing
  bool ayuda_pestana_ = false;    // the marquee shows the tab's help (right after L / R)
  int pestana_ = 0;
  int fila_pruebas_ = 0;
  std::string aviso_;
  std::vector<xmow::bench::Entrada> pruebas_;
  std::string error_pruebas_;
};

// 1.0.2: the unlock toast (menu closed, top right, 4 s) in the menu's look: the icon, "ACHIEVEMENT UNLOCKED   N G", the
// name and the description, in a small rounded panel the presenter clears by itself (rex::ui::FijarPainel `ms`).
void AvisoConquista(const rex::system::AchievementInfo& item, bool menu_abierto) {
  const auto [W, H] = Pantalla();
  const float s = float(H) / 720.0f;
  const float font = std::round(22.0f * s), small = std::round(18.0f * s);
  const float w = std::min(float(W) * 0.42f, font * 24.0f), h = font * 3.6f;
  Lienzo l{static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
  l.Caja(0, 0, w, h, ConAlfa(kNegro, 0.90f), 8.0f * s);
  l.Borde(0, 0, w, h, kAcento, 2.0f * s, 8.0f * s);
  const float pad = font * 0.5f, lado = h - 2.0f * pad;
  float tx = pad;
  if (rex::ui::IconoCompartido icono = Icono(item.image_id)) {
    l.Imagen(pad, pad, lado, icono->rgba, int(icono->ancho), int(icono->alto), false);
    tx = pad * 2.0f + lado;
  }
  const float tw = w - tx - pad;
  l.Texto(tx, pad, Cortar(fmt::format("ACHIEVEMENT UNLOCKED   {} G", item.gamerscore), small, tw), small, kAcento);
  l.Texto(tx, pad + small * 1.3f, Cortar(item.label, font, tw), font, kTexto);
  if (!item.description.empty()) {
    l.Texto(tx, pad + small * 1.3f + font * 1.25f, Cortar(item.description, small, tw), small, kTextoTenue);
  }
  if (!menu_abierto) {  // the open menu owns the panel (the list shows the new unlock)
    rex::ui::FijarPainel(l.Rgba(), uint32_t(w), uint32_t(h), int32_t(float(W) - w - font), int32_t(font), 4000);
  }
  REXLOG_INFO("[xmow menu] achievement unlocked: {} {}", item.id, item.label);
}

// =====================================================================================================================
// The controller filter: chords, menu state, input blocking
// =====================================================================================================================

struct Estado {
  std::mutex candado;
  bool instalado = false;
  bool abierto = false;  // 0.1.38: the one menu is open
  MenuUnico menu;
  std::array<uint64_t, 8> antes{};   // buttons held at each slot's previous poll
  std::array<bool, 8> soltar{};      // after closing: the slot stays blocked until all its buttons are released
  bool bancada_vista = false;        // 0.1.34b: a blocking bench test had the controller at the previous poll
};
Estado& ElEstado() {
  static Estado e;
  return e;
}

// 0.1.39: closing saves (as Lost Planet 3's menu): every key of the menu goes to xmow.toml when anything changed, and the
// pending "*" values become the written ones. No change, no write.
void Cerrar(Estado& e) {
  e.abierto = false;
  e.soltar.fill(true);
  Datos& d = LosDatos();
  if (d.sucio || !d.pendientes.empty()) {
    const bool ok = GuardarTodo();
    XMOW_LOG_CONTEXTO("[xmow menu] saved on close ({})", ok ? "ok" : "FAILED");
  }
  rex::ui::FijarPainel({}, 0, 0, 0, 0);
  XMOW_LOG_CONTEXTO("[xmow menu] closed");
}

// The + and - chord opens the menu on SETTINGS; pressed again while it is open it closes (and saves).
void Alternar(Estado& e) {
  e.antes.fill(UINT64_MAX);  // what is held now (the chord) does not count as a new press
  e.soltar.fill(false);
  if (e.abierto) {
    Cerrar(e);
    return;
  }
  LosDatos().pendientes.clear();
  e.abierto = true;
  e.menu.Abrir();
  XMOW_LOG_CONTEXTO("[xmow menu] opened on SETTINGS");
}

bool Filtro(size_t ranura, uint64_t botones) {
  Estado& e = ElEstado();
  std::lock_guard<std::mutex> cerrojo(e.candado);
  if (!e.instalado) return false;
  if (ranura >= e.antes.size()) return e.abierto || xmow::bench::Bloqueante();
  const uint64_t antes = std::exchange(e.antes[ranura], botones);
  if (e.soltar[ranura]) {
    if (botones == 0) e.soltar[ranura] = false;
    return true;
  }
  // 0.1.34: while a blocking bench test runs the game sees an idle controller and no menu opens; B aborts the test.
  // 0.1.34b (review S4): with no frame for 5 s the controller goes back to the game.
  if (xmow::bench::Bloqueante() && !xmow::bench::AnilloParado()) {
    e.bancada_vista = true;
    if (botones & ~antes & kBotonB) xmow::bench::Abortar("B pressed");
    return true;
  }
  // 0.1.34b (review S1): when the test ends (B, DONE or the ring stopped), what is held then (the B that aborted) does
  // not reach the game: every slot stays blocked until all its buttons are released, as after closing a menu.
  if (e.bancada_vista) {
    e.bancada_vista = false;
    e.soltar.fill(true);
    if (botones == 0) e.soltar[ranura] = false;
    return true;
  }
  // A held chord is always swallowed; only its rising edge opens / closes the menu.
  if (kAcordeRapido != 0 && (botones & kAcordeRapido) == kAcordeRapido) {
    if ((antes & kAcordeRapido) != kAcordeRapido) Alternar(e);
    return true;
  }
  if (!e.abierto) return false;
  const uint64_t pulsados = botones & ~antes & kControles;
  if (pulsados & kBotonMas) {
    Cerrar(e);  // + closes (and saves), as in Lost Planet 3
  } else if (pulsados & kBotonB) {
    e.menu.Atras();  // B only goes back from an achievement's card or the bench list; otherwise it does nothing
  } else if (pulsados) {
    if (!e.menu.Pulsar(pulsados)) Cerrar(e);
  }
  return true;  // the game does not see the controller while a menu is open
}

}  // namespace

void Instalar(const std::filesystem::path& config, rex::system::AchievementManager* conquistas) {
  Estado& e = ElEstado();
  {
    std::lock_guard<std::mutex> cerrojo(e.candado);
    Datos& d = LosDatos();
    d.config = config;
    d.conquistas = conquistas;
    if (conquistas) {
      // The catalog comes from the game's XDBF (KernelState::LoadAchievementsData, when the module is set) and the
      // unlock state from <user_root>/achievements/<TITLEID>.toml.
      const auto catalogo = conquistas->ListAchievements();
      size_t ganadas = 0;
      for (const auto& item : catalogo) ganadas += conquistas->IsUnlocked(item.id) ? 1 : 0;
      REXLOG_INFO("[xmow menu] achievements: {} in the catalog, {} unlocked", catalogo.size(), ganadas);
      // The toast: AchievementManager calls this for every unlock the kernel shows (XGIUserWriteAchievements). The
      // app returns no ImGui toast (XmowApp::CreateAchievementNotificationDialog), this one is the overlay's.
      d.oyente = conquistas->RegisterNotificationCallback([](const rex::system::AchievementEvent& evento) {
        Estado& estado = ElEstado();
        std::lock_guard<std::mutex> candado(estado.candado);
        if (estado.instalado) AvisoConquista(evento.achievement, estado.abierto);
      });
    }
    d.claves.clear();
    auto anadir = [&d](const char* nombre) {
      if (BuscarClave(nombre)) return;  // listed in both menus (audio_mute, xmow_niebla_altura)
      const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(nombre);
      if (!info) {
        REXLOG_WARN("[xmow menu] cvar {} is not in this build: its row is hidden", nombre);
        return;
      }
      Clave c;
      c.nombre = info->name;
      c.compilado = info->default_value;
      c.defecto = c.compilado;  // xmow_padrao.toml may change it (CargarPadrao)
      c.fabrica = c.compilado;
      for (const ValorFabrica& f : kFabrica) {
        if (c.nombre == f.cvar) c.fabrica = f.valor;
      }
      c.texto = info->type == rex::cvar::FlagType::String;
      d.claves.push_back(std::move(c));
    };
    for (const char* nombre : kQuickCvars) anadir(nombre);
    for (const AdvancedCategory& c : kCategories) {
      for (const AdvancedOption& o : c.options) anadir(o.cvar);
    }
    CargarPadrao();
    e.menu.Preparar();
    e.instalado = true;
    REXLOG_INFO("[xmow menu] installed: one menu with tabs (L / R): + and - opens / closes it on SETTINGS (saves on "
                "close); {} cvars; config {}",
                d.claves.size(), config.string());
  }
  rex::input::FijarFiltroMando(&Filtro);
}

void Desinstalar() {
  Estado& e = ElEstado();
  rex::system::AchievementManager* gerente = nullptr;
  rex::system::AchievementListenerHandle oyente = 0;
  {
    std::lock_guard<std::mutex> cerrojo(e.candado);
    Datos& d = LosDatos();
    gerente = std::exchange(d.conquistas, nullptr);
    oyente = std::exchange(d.oyente, 0);
  }
  // Outside the menu's lock: the manager may be dispatching the toast listener (which takes it) right now.
  if (gerente && oyente) gerente->UnregisterCallback(oyente);
  rex::ui::AvisarSuperposicion({});
  rex::ui::FijarPainel({}, 0, 0, 0, 0);
}

}  // namespace gow2::menu
