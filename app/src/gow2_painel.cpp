// xmow-g2 (from gears2-nx) - the menu's picture, drawn on the CPU: see gow2_painel.h (modified by Houndbr, 2026-12-09).

#include "gow2_painel.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <tuple>

#include <rex/logging.h>

#if defined(__SWITCH__)
#include <switch.h>
#endif

// The SDK's copy of stb_truetype (Dear ImGui's); static, so nothing clashes with ImGui's own.
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

namespace gow2::painel {

namespace {

struct Fuente {
  std::once_flag una_vez;
  bool lista = false;
  stbtt_fontinfo info{};
  int ascenso = 0, descenso = 0, espacio = 0;
};
Fuente& LaFuente() {
  static Fuente f;
  return f;
}

// The console's shared font (Standard: Latin, accents), loaded once.
Fuente& Cargar() {
  Fuente& f = LaFuente();
  std::call_once(f.una_vez, [&f] {
#if defined(__SWITCH__)
    if (R_FAILED(plInitialize(PlServiceType_User))) {
      REXLOG_WARN("[xmow menu] pl service unavailable: no menu font");
      return;
    }
    PlFontData datos{};
    if (R_FAILED(plGetSharedFontByType(&datos, PlSharedFontType_Standard)) || !datos.address) {
      REXLOG_WARN("[xmow menu] the console's font is unavailable");
      return;
    }
    const auto* bytes = static_cast<const unsigned char*>(datos.address);
    if (!stbtt_InitFont(&f.info, bytes, stbtt_GetFontOffsetForIndex(bytes, 0))) {
      REXLOG_WARN("[xmow menu] the console's font could not be read");
      return;
    }
    stbtt_GetFontVMetrics(&f.info, &f.ascenso, &f.descenso, &f.espacio);
    f.lista = true;
    REXLOG_INFO("[xmow menu] console font loaded ({} bytes)", datos.size);
#endif
  });
  return f;
}

// One glyph at one size, rendered once.
struct Glifo {
  std::vector<uint8_t> alfa;
  int w = 0, h = 0, x0 = 0, y0 = 0;
  float avance = 0;
};
std::mutex g_candado_glifos;
std::map<std::pair<uint32_t, int>, Glifo>& Glifos() {
  static std::map<std::pair<uint32_t, int>, Glifo> m;
  return m;
}

const Glifo& ElGlifo(Fuente& f, uint32_t cp, float px) {
  const int clave_px = int(std::lround(px * 4));
  auto& m = Glifos();
  const auto clave = std::make_pair(cp, clave_px);
  if (auto it = m.find(clave); it != m.end()) return it->second;
  Glifo g;
  const float escala = stbtt_ScaleForPixelHeight(&f.info, px);
  int avance = 0, izquierda = 0;
  stbtt_GetCodepointHMetrics(&f.info, int(cp), &avance, &izquierda);
  g.avance = float(avance) * escala;
  int x1 = 0, y1 = 0;
  stbtt_GetCodepointBitmapBox(&f.info, int(cp), escala, escala, &g.x0, &g.y0, &x1, &y1);
  g.w = std::max(0, x1 - g.x0);
  g.h = std::max(0, y1 - g.y0);
  if (g.w && g.h) {
    g.alfa.resize(size_t(g.w) * size_t(g.h));
    stbtt_MakeCodepointBitmap(&f.info, g.alfa.data(), g.w, g.h, g.w, escala, escala, int(cp));
  }
  return m.emplace(clave, std::move(g)).first->second;
}

// The next code point of UTF-8 text ('?' for a broken sequence).
uint32_t SiguienteCodigo(std::string_view s, size_t& i) {
  const auto b = static_cast<unsigned char>(s[i++]);
  if (b < 0x80) return b;
  int resto = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : -1;
  if (resto < 0) return '?';
  uint32_t cp = b & (0x3F >> resto);
  while (resto-- > 0) {
    if (i >= s.size() || (static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) return '?';
    cp = (cp << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
  }
  return cp;
}

// Coverage of a pixel by a rounded box (signed distance, one pixel of smoothing).
float CoberturaCaja(float px, float py, float x, float y, float w, float h, float r) {
  const float cx = x + w * 0.5f, cy = y + h * 0.5f;
  r = std::min(r, std::min(w, h) * 0.5f);
  const float qx = std::fabs(px - cx) - (w * 0.5f - r);
  const float qy = std::fabs(py - cy) - (h * 0.5f - r);
  // hypot only near the corners (both outside): the rest of a big box is a plain distance.
  const float d = (qx > 0 && qy > 0) ? std::hypot(qx, qy) - r : std::max(qx, qy) - r;
  return std::clamp(0.5f - d, 0.0f, 1.0f);
}

}  // namespace

bool FuenteLista() { return Cargar().lista; }

float AnchoTexto(std::string_view texto, float px) {
  Fuente& f = Cargar();
  if (!f.lista) return 0;
  std::lock_guard cerrojo(g_candado_glifos);
  const float escala = stbtt_ScaleForPixelHeight(&f.info, px);
  float ancho = 0;
  uint32_t anterior = 0;
  for (size_t i = 0; i < texto.size();) {
    const uint32_t cp = SiguienteCodigo(texto, i);
    if (anterior) ancho += float(stbtt_GetCodepointKernAdvance(&f.info, int(anterior), int(cp))) * escala;
    ancho += ElGlifo(f, cp, px).avance;
    anterior = cp;
  }
  return ancho;
}

float AltoLinea(float px) {
  Fuente& f = Cargar();
  if (!f.lista) return px;
  const float escala = stbtt_ScaleForPixelHeight(&f.info, px);
  return float(f.ascenso - f.descenso + f.espacio) * escala;
}

Lienzo::Lienzo(uint32_t ancho, uint32_t alto) : ancho_(ancho), alto_(alto), px_(size_t(ancho) * alto * 4, 0) {}

void Lienzo::Mezclar(int x, int y, Color c, float cobertura) {
  if (x < 0 || y < 0 || uint32_t(x) >= ancho_ || uint32_t(y) >= alto_ || cobertura <= 0) return;
  const float a = std::clamp(c.a * cobertura, 0.0f, 1.0f);
  uint8_t* d = &px_[(size_t(y) * ancho_ + size_t(x)) * 4];
  const float resto = 1.0f - a;
  const float fuente[4] = {c.r * a, c.g * a, c.b * a, a};
  for (int k = 0; k < 4; ++k) {
    const float v = fuente[k] * 255.0f + float(d[k]) * resto;
    d[k] = uint8_t(std::clamp(v + 0.5f, 0.0f, 255.0f));
  }
}

void Lienzo::Caja(float x, float y, float w, float h, Color c, float radio) {
  if (w <= 0 || h <= 0) return;
  const int x0 = std::max(0, int(std::floor(x))), y0 = std::max(0, int(std::floor(y)));
  const int x1 = std::min(int(ancho_), int(std::ceil(x + w))), y1 = std::min(int(alto_), int(std::ceil(y + h)));
  for (int j = y0; j < y1; ++j) {
    for (int i = x0; i < x1; ++i) {
      float cob;
      if (radio > 0) {
        cob = CoberturaCaja(float(i) + 0.5f, float(j) + 0.5f, x, y, w, h, radio);
      } else {
        const float cx = std::clamp(std::min(float(i + 1), x + w) - std::max(float(i), x), 0.0f, 1.0f);
        const float cy = std::clamp(std::min(float(j + 1), y + h) - std::max(float(j), y), 0.0f, 1.0f);
        cob = cx * cy;
      }
      Mezclar(i, j, c, cob);
    }
  }
}

void Lienzo::Borde(float x, float y, float w, float h, Color c, float grosor, float radio) {
  const int x0 = std::max(0, int(std::floor(x))), y0 = std::max(0, int(std::floor(y)));
  const int x1 = std::min(int(ancho_), int(std::ceil(x + w))), y1 = std::min(int(alto_), int(std::ceil(y + h)));
  for (int j = y0; j < y1; ++j) {
    const bool fila_interior = float(j) > y + grosor + radio + 1 && float(j + 1) < y + h - grosor - radio - 1;
    for (int i = x0; i < x1; ++i) {
      if (fila_interior && float(i) > x + grosor + radio + 1 && float(i + 1) < x + w - grosor - radio - 1) {
        i = int(std::ceil(x + w - grosor - radio - 1)) - 1;  // the inside: nothing to draw
        continue;
      }
      const float px = float(i) + 0.5f, py = float(j) + 0.5f;
      const float fuera = CoberturaCaja(px, py, x, y, w, h, radio);
      const float dentro = CoberturaCaja(px, py, x + grosor, y + grosor, w - 2 * grosor, h - 2 * grosor,
                                         std::max(0.0f, radio - grosor));
      Mezclar(i, j, c, fuera - dentro);
    }
  }
}

void Lienzo::Triangulo(float x0, float y0, float x1, float y1, float x2, float y2, Color c) {
  const int bx0 = std::max(0, int(std::floor(std::min({x0, x1, x2}))));
  const int by0 = std::max(0, int(std::floor(std::min({y0, y1, y2}))));
  const int bx1 = std::min(int(ancho_), int(std::ceil(std::max({x0, x1, x2}))));
  const int by1 = std::min(int(alto_), int(std::ceil(std::max({y0, y1, y2}))));
  auto borde = [](float ax, float ay, float bx, float by, float px, float py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
  };
  const float area = borde(x0, y0, x1, y1, x2, y2);
  if (std::fabs(area) < 1e-3f) return;
  for (int j = by0; j < by1; ++j) {
    for (int i = bx0; i < bx1; ++i) {
      int dentro = 0;  // 4 x 4 samples
      for (int sy = 0; sy < 4; ++sy) {
        for (int sx = 0; sx < 4; ++sx) {
          const float px = float(i) + (float(sx) + 0.5f) / 4, py = float(j) + (float(sy) + 0.5f) / 4;
          const float w0 = borde(x1, y1, x2, y2, px, py), w1 = borde(x2, y2, x0, y0, px, py),
                      w2 = borde(x0, y0, x1, y1, px, py);
          if (area > 0 ? (w0 >= 0 && w1 >= 0 && w2 >= 0) : (w0 <= 0 && w1 <= 0 && w2 <= 0)) ++dentro;
        }
      }
      Mezclar(i, j, c, float(dentro) / 16.0f);
    }
  }
}

float Lienzo::Texto(float x, float y, std::string_view texto, float px, Color c) {
  Fuente& f = Cargar();
  if (!f.lista) return 0;
  std::lock_guard cerrojo(g_candado_glifos);
  const float escala = stbtt_ScaleForPixelHeight(&f.info, px);
  const float base = y + float(f.ascenso) * escala;
  float pluma = x;
  uint32_t anterior = 0;
  for (size_t i = 0; i < texto.size();) {
    const uint32_t cp = SiguienteCodigo(texto, i);
    if (anterior) pluma += float(stbtt_GetCodepointKernAdvance(&f.info, int(anterior), int(cp))) * escala;
    const Glifo& g = ElGlifo(f, cp, px);
    const int ox = int(std::lround(pluma)) + g.x0, oy = int(std::lround(base)) + g.y0;
    for (int j = 0; j < g.h; ++j) {
      for (int k = 0; k < g.w; ++k) {
        const uint8_t a = g.alfa[size_t(j) * size_t(g.w) + size_t(k)];
        if (a) Mezclar(ox + k, oy + j, c, float(a) / 255.0f);
      }
    }
    pluma += g.avance;
    anterior = cp;
  }
  return pluma - x;
}

void Lienzo::Imagen(float x, float y, float lado, const std::vector<uint8_t>& rgba, int w, int h, bool gris) {
  if (w <= 0 || h <= 0 || rgba.size() < size_t(w) * size_t(h) * 4 || lado <= 0) return;
  const int x0 = int(std::lround(x)), y0 = int(std::lround(y)), n = int(std::lround(lado));
  for (int j = 0; j < n; ++j) {
    for (int i = 0; i < n; ++i) {
      // Box filter over the source texels this pixel covers.
      const int sx0 = i * w / n, sx1 = std::max(sx0 + 1, (i + 1) * w / n);
      const int sy0 = j * h / n, sy1 = std::max(sy0 + 1, (j + 1) * h / n);
      float suma[4] = {0, 0, 0, 0};
      int cuenta = 0;
      for (int sy = sy0; sy < sy1 && sy < h; ++sy) {
        for (int sx = sx0; sx < sx1 && sx < w; ++sx) {
          const uint8_t* s = &rgba[(size_t(sy) * size_t(w) + size_t(sx)) * 4];
          const float a = float(s[3]) / 255.0f;
          for (int k = 0; k < 3; ++k) suma[k] += float(s[k]) / 255.0f * a;
          suma[3] += a;
          ++cuenta;
        }
      }
      if (!cuenta || suma[3] <= 0) continue;
      Color c{suma[0] / suma[3], suma[1] / suma[3], suma[2] / suma[3], suma[3] / float(cuenta)};
      if (gris) {
        const float l = (0.299f * c.r + 0.587f * c.g + 0.114f * c.b) * 0.35f;
        c.r = c.g = c.b = l;
      }
      Mezclar(x0 + i, y0 + j, c, 1.0f);
    }
  }
}

std::vector<uint8_t> Lienzo::Rgba() const {
  std::vector<uint8_t> salida(px_.size());
  for (size_t i = 0; i < px_.size(); i += 4) {
    const uint8_t a = px_[i + 3];
    salida[i + 3] = a;
    if (!a) {
      salida[i] = salida[i + 1] = salida[i + 2] = 0;
      continue;
    }
    for (int k = 0; k < 3; ++k) salida[i + k] = uint8_t(std::min(255, (int(px_[i + k]) * 255 + a / 2) / a));
  }
  return salida;
}

}  // namespace gow2::painel
