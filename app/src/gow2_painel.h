// xmow-g2 (from gears2-nx) - the menu's picture, drawn on the CPU (modified by Houndbr, 2026-12-09).
//
// Lost Planet 3's menu look (modelo-menu-port, section 1.1) without Dear ImGui: an ImGui drawer moves presentation to
// the UI thread (Gears of War 2 3: black screen). The menu draws into a Lienzo (rounded boxes, borders, triangles, text in
// the console's own font, icons) and hands the RGBA picture to the presenter (rex::ui::FijarPainel), which lays it over
// the game with alpha blending. Redrawn only when something on it changes.

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace gow2::painel {

struct Color {
  float r = 0, g = 0, b = 0, a = 1;
};

class Lienzo {
 public:
  Lienzo(uint32_t ancho, uint32_t alto);

  uint32_t ancho() const { return ancho_; }
  uint32_t alto() const { return alto_; }

  // A filled box; `radio` rounds its corners.
  void Caja(float x, float y, float w, float h, Color c, float radio = 0);
  // A box's outline, `grosor` pixels wide, inside the box.
  void Borde(float x, float y, float w, float h, Color c, float grosor, float radio = 0);
  void Triangulo(float x0, float y0, float x1, float y1, float x2, float y2, Color c);
  // A line of UTF-8 text with its top at y, `px` pixels high; returns its width. Characters the font lacks are skipped.
  float Texto(float x, float y, std::string_view texto, float px, Color c);
  // A RGBA image (straight alpha) scaled to lado x lado; `gris` = locked achievement (dark grey).
  void Imagen(float x, float y, float lado, const std::vector<uint8_t>& rgba, int w, int h, bool gris);

  // The picture for the presenter: RGBA8, straight alpha.
  std::vector<uint8_t> Rgba() const;

 private:
  void Mezclar(int x, int y, Color c, float cobertura);
  uint32_t ancho_, alto_;
  std::vector<uint8_t> px_;  // premultiplied RGBA8 (a float buffer would be 26 MB docked)
};

// The console's font is loaded (Lienzo::Texto draws nothing without it).
bool FuenteLista();
// The width of a line of text at `px` pixels.
float AnchoTexto(std::string_view texto, float px);
// The font's line height for `px`.
float AltoLinea(float px);

}  // namespace gow2::painel
