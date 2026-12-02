// XMOW zh (01/12): Chinese text, from chinese.dat next to the NRO.
//
// chinese.dat holds no game data, only recipes. Each recipe rebuilds one game file from the player's own disc:
// COPY ops take a range of the original file, LIT ops add our bytes (Chinese strings, CJK glyph outlines, numbers).
// It rebuilds up to seven files (any of the targets below that the dat lists):
//   WGame/Localization/Xenon/Coalesced_int.bin  every visible string (UI, tutorials, objectives) with Chinese values;
//   WGame/CookedXenon/WGame.xxx                 the package unpacked, plus the UI font library (Scaleform GFx,
//                                               UI_Menus.Fontlib.gfxfontlib) with the CJK glyphs merged in;
//   WGame/CookedXenon/Engine.xxx (zh5),
//   WGame/CookedXenon/Startup_int.xxx,          the UE3 texture fonts (EngineFonts.*, UI_Fonts.*) that draw the
//   OnlineSubsystemLive_LOC_int.xxx,            title screen, HUD and subtitles, unpacked, with CJK pages and
//   sent1a_cin_intro_LOC_int.xxx                characters appended (added 01/12 after the zh3 console test);
//   WGame/Xbox360TOC.txt                        the new sizes of those files.
// The output goes to zh/ next to the NRO once (zh/stamp holds the crc of chinese.dat). Every source and output
// is checked by size and CRC-32, so a different disc or a broken file only leaves the game in English.
// The SDK's file tree then serves those files in place of the disc's (sdk patch 1047, g_host_path_redirect).
//
// The language key "Chinese" (or "System" on a console set to Chinese) turns it on; the game itself runs in English.

#include <rex/filesystem/devices/host_path_entry.h>
#include <rex/logging.h>
#include <rex/system/flags.h>
#include <rex/system/lzx.h>
#include <rex/system/xmemory.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace xmow_zh {
namespace {

using Buf = std::vector<uint8_t>;

std::filesystem::path g_package;
std::once_flag g_once;
bool g_ready = false;

struct Target {
  const char* rel;  // under game_root
  std::filesystem::path out;
  bool built = false;  // listed in chinese.dat and written to zh/
};
Target g_targets[] = {{"WGame/Localization/Xenon/Coalesced_int.bin", {}},
                      {"WGame/CookedXenon/WGame.xxx", {}},
                      {"WGame/CookedXenon/Engine.xxx", {}},
                      {"WGame/CookedXenon/Startup_int.xxx", {}},
                      {"WGame/CookedXenon/OnlineSubsystemLive_LOC_int.xxx", {}},
                      {"WGame/CookedXenon/sent1a_cin_intro_LOC_int.xxx", {}},
                      {"WGame/Xbox360TOC.txt", {}}};
constexpr uint32_t kTargetCount = sizeof(g_targets) / sizeof(g_targets[0]);

uint32_t Crc32(const uint8_t* p, size_t n, uint32_t c = 0) {
  static uint32_t table[256];
  static bool built = false;
  if (!built) {
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t v = i;
      for (int k = 0; k < 8; k++) v = (v & 1) ? 0xEDB88320u ^ (v >> 1) : v >> 1;
      table[i] = v;
    }
    built = true;
  }
  c = ~c;
  for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return ~c;
}

bool ReadFile(const std::filesystem::path& path, Buf& out) {
  FILE* f = std::fopen(path.string().c_str(), "rb");
  if (!f) return false;
  std::fseek(f, 0, SEEK_END);
  const long n = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  out.resize(n > 0 ? size_t(n) : 0);
  const bool ok = n >= 0 && std::fread(out.data(), 1, out.size(), f) == out.size();
  std::fclose(f);
  return ok;
}

bool WriteFile(const std::filesystem::path& path, const uint8_t* data, size_t n) {
  const std::filesystem::path tmp = path.string() + ".tmp";
  FILE* f = std::fopen(tmp.string().c_str(), "wb");
  if (!f) return false;
  bool ok = std::fwrite(data, 1, n, f) == n;
  ok = (std::fclose(f) == 0) && ok;
  std::error_code ec;
  if (ok) {
    std::filesystem::remove(path, ec);
    std::filesystem::rename(tmp, path, ec);
    ok = !ec;
  }
  if (!ok) std::filesystem::remove(tmp, ec);
  return ok;
}

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
void PutBe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v >> 24);
  p[1] = uint8_t(v >> 16);
  p[2] = uint8_t(v >> 8);
  p[3] = uint8_t(v);
}

// ---- UE3 360 package unpack (same as the host tool tools/zh/ue3pkg) ----
// The unpacked image keeps the summary up to the chunk count, with CompressionFlags 0 and 0 chunks, then the rest.
bool UnpackPackage(const Buf& raw, Buf& out, std::string& err) {
  size_t p = 0;
  auto u32 = [&](uint32_t& v) {
    if (p + 4 > raw.size()) return false;
    v = Be32(&raw[p]);
    p += 4;
    return true;
  };
  uint32_t tag, ver, hdr, n;
  if (!u32(tag) || tag != 0x9E2A83C1u || !u32(ver) || !u32(hdr) || !u32(n)) return err = "not a package", false;
  int32_t folder = int32_t(n);
  p += folder < 0 ? size_t(-folder) * 2 : size_t(folder);
  uint32_t skip;
  for (int i = 0; i < 8; i++)  // package flags, names, exports, imports, depends
    if (!u32(skip)) return err = "short summary", false;
  p += 16;  // guid
  uint32_t gens;
  if (!u32(gens)) return err = "short summary", false;
  p += size_t(gens) * 12;
  uint32_t engine, cooked, comp;
  if (!u32(engine) || !u32(cooked) || !u32(comp)) return err = "short summary", false;
  const size_t count_pos = p;
  uint32_t chunks;
  if (!u32(chunks) || chunks == 0 || chunks > 100000) return err = "no chunks", false;
  if (!(comp & 4)) return err = "not LZX", false;
  struct Chunk {
    uint32_t uo, us, co, cs;
  };
  std::vector<Chunk> list(chunks);
  for (auto& c : list)
    if (!u32(c.uo) || !u32(c.us) || !u32(c.co) || !u32(c.cs)) return err = "short chunk table", false;
  const size_t chunk_end = p;
  uint64_t total = 0;
  uint32_t first = UINT32_MAX;
  for (auto& c : list) {
    total = std::max<uint64_t>(total, uint64_t(c.uo) + c.us);
    first = std::min(first, c.uo);
  }
  const size_t head = count_pos + 4;
  if (total > 0x10000000 || head > first || chunk_end + (first - head) > raw.size()) return err = "bad sizes", false;
  out.assign(size_t(total), 0);
  std::memcpy(out.data(), raw.data(), count_pos);
  PutBe32(&out[count_pos - 4], 0);
  PutBe32(&out[count_pos], 0);
  std::memcpy(&out[head], &raw[chunk_end], first - head);
  Buf cat;
  for (size_t i = 0; i < list.size(); i++) {
    const Chunk& c = list[i];
    if (uint64_t(c.co) + c.cs > raw.size() || c.cs < 16) return err = "chunk beyond file", false;
    const uint8_t* q = &raw[c.co];
    if (Be32(q) != 0x9E2A83C1u) return err = "chunk without header", false;
    const uint32_t bs = Be32(q + 4), sum_u = Be32(q + 12);
    if (bs == 0 || bs > 0x100000) return err = "bad block size", false;
    const uint32_t nb = (sum_u + bs - 1) / bs;
    size_t tp = 16, dp = 16 + size_t(nb) * 8, uo = 0;
    if (dp > c.cs) return err = "bad block table", false;
    for (uint32_t k = 0; k < nb; k++) {
      const uint32_t cz = Be32(q + tp + k * 8), uz = Be32(q + tp + k * 8 + 4);
      if (dp + cz > c.cs || uo + uz > c.us) return err = "block overflow", false;
      // A block is a run of XMemCompress frames: [u16be size] or [0xFF, u16be unpacked, u16be size], then data.
      cat.clear();
      const uint8_t* s = q + dp;
      size_t sp = 0;
      while (sp + 2 <= cz) {
        size_t len;
        if (s[sp] == 0xFF) {
          if (sp + 5 > cz) break;
          len = size_t(s[sp + 3]) << 8 | s[sp + 4];
          sp += 5;
        } else {
          len = size_t(s[sp]) << 8 | s[sp + 1];
          sp += 2;
        }
        if (len == 0 || sp + len > cz) break;
        cat.insert(cat.end(), s + sp, s + sp + len);
        sp += len;
      }
      cat.resize(cat.size() + 16, 0);
      if (::lzx_decompress(cat.data(), cat.size(), &out[c.uo + uo], uz, 0x20000, nullptr, 0) != 0)
        return err = "LZX error in chunk " + std::to_string(i), false;
      dp += cz;
      uo += uz;
    }
  }
  return true;
}

// ---- chinese.dat ----
struct Reader {
  const Buf& b;
  size_t p = 0;
  bool bad = false;
  explicit Reader(const Buf& buf) : b(buf) {}
  const uint8_t* take(size_t n) {
    if (bad || p + n > b.size()) {
      bad = true;
      return nullptr;
    }
    const uint8_t* r = &b[p];
    p += n;
    return r;
  }
  uint32_t u32() {
    const uint8_t* q = take(4);
    return q ? uint32_t(q[0]) | uint32_t(q[1]) << 8 | uint32_t(q[2]) << 16 | uint32_t(q[3]) << 24 : 0;
  }
  uint16_t u16() {
    const uint8_t* q = take(2);
    return q ? uint16_t(q[0] | q[1] << 8) : 0;
  }
  uint8_t u8() {
    const uint8_t* q = take(1);
    return q ? q[0] : 0;
  }
};

bool Build(const std::filesystem::path& game_root, const Buf& dat, uint32_t dat_crc) {
  Reader r(dat);
  const uint8_t* magic = r.take(4);
  if (!magic || std::memcmp(magic, "XMZH", 4) != 0 || r.u32() != 1) {
    REXLOG_ERROR("xmow zh: chinese.dat is not a version 1 file");
    return false;
  }
  const uint32_t files = r.u32();
  const uint32_t body_crc = r.u32();
  if (r.bad || files == 0 || files > kTargetCount || Crc32(&dat[r.p], dat.size() - r.p) != body_crc) {
    REXLOG_ERROR("xmow zh: chinese.dat is damaged (crc)");
    return false;
  }
  const std::filesystem::path dir = g_package / "zh";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  {
    Buf stamp;
    if (ReadFile(dir / "stamp", stamp) && stamp.size() == 4 && std::memcmp(stamp.data(), &dat_crc, 4) == 0) {
      // zh/ only ever holds files of the dat named by the stamp: a rebuild removes all of them first.
      uint32_t n = 0;
      for (auto& t : g_targets) n += (t.built = std::filesystem::is_regular_file(t.out, ec)) ? 1 : 0;
      if (n == files) {
        REXLOG_INFO("xmow zh: zh/ is up to date ({} files)", n);
        return true;
      }
      for (auto& t : g_targets) t.built = false;
    }
  }
  std::filesystem::remove(dir / "stamp", ec);
  for (auto& t : g_targets) std::filesystem::remove(t.out, ec);
  for (uint32_t f = 0; f < files; f++) {
    const uint8_t kind = r.u8();
    const uint16_t plen = r.u16();
    const uint8_t* pd = r.take(plen);
    const uint32_t src_size = r.u32(), src_crc = r.u32(), out_size = r.u32(), out_crc = r.u32(), ops = r.u32();
    if (r.bad) return false;
    const std::string rel(reinterpret_cast<const char*>(pd), plen);
    Target* target = nullptr;
    for (auto& t : g_targets)
      if (rel == t.rel) target = &t;
    if (!target || target->built) {
      REXLOG_ERROR("xmow zh: chinese.dat names an unknown file {}", rel);
      return false;
    }
    Buf src;
    if (!ReadFile(game_root / rel, src)) {
      REXLOG_ERROR("xmow zh: cannot read {}", (game_root / rel).string());
      return false;
    }
    if (kind == 1) {
      Buf unpacked;
      std::string err;
      if (!UnpackPackage(src, unpacked, err)) {
        REXLOG_ERROR("xmow zh: {}: {}", rel, err);
        return false;
      }
      src.swap(unpacked);
    }
    if (src.size() != src_size || Crc32(src.data(), src.size()) != src_crc) {
      REXLOG_ERROR("xmow zh: {} is not the file this chinese.dat was made for (size {}, expected {})", rel,
                   src.size(), src_size);
      return false;
    }
    Buf out;
    out.reserve(out_size);
    for (uint32_t o = 0; o < ops && !r.bad; o++) {
      const uint8_t op = r.u8();
      if (op == 0) {
        const uint32_t off = r.u32(), len = r.u32();
        if (uint64_t(off) + len > src.size()) return false;
        out.insert(out.end(), src.begin() + off, src.begin() + off + len);
      } else {
        const uint32_t len = r.u32();
        const uint8_t* q = r.take(len);
        if (!q) return false;
        out.insert(out.end(), q, q + len);
      }
    }
    if (r.bad || out.size() != out_size || Crc32(out.data(), out.size()) != out_crc) {
      REXLOG_ERROR("xmow zh: {}: rebuilt file does not check out", rel);
      return false;
    }
    if (!WriteFile(target->out, out.data(), out.size())) {
      REXLOG_ERROR("xmow zh: cannot write {}", target->out.string());
      return false;
    }
    REXLOG_INFO("xmow zh: wrote {} ({} bytes)", target->out.string(), out.size());
    target->built = true;
  }
  if (r.p != dat.size()) {
    REXLOG_ERROR("xmow zh: chinese.dat has {} extra bytes", dat.size() - r.p);
    for (auto& t : g_targets) t.built = false;
    return false;
  }
  return WriteFile(dir / "stamp", reinterpret_cast<const uint8_t*>(&dat_crc), 4);
}

void Prepare(const std::filesystem::path& game_root) {
  if (!rex::system::ChineseRequested()) return;
  const std::filesystem::path dat_path = g_package / "chinese.dat";
  Buf dat;
  if (!ReadFile(dat_path, dat)) {
    REXLOG_WARN("xmow zh: Chinese was asked for, but {} is missing; the game stays in English", dat_path.string());
    return;
  }
  for (auto& t : g_targets) t.out = g_package / "zh" / std::filesystem::path(t.rel).filename();
  const uint32_t dat_crc = Crc32(dat.data(), dat.size());
  g_ready = Build(game_root, dat, dat_crc);
  REXLOG_INFO("xmow zh: Chinese text {}", g_ready ? "on" : "off (see above); the game stays in English");
}

std::string Lower(std::string s) {
  for (auto& c : s) c = c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool Redirect(std::string_view, const std::filesystem::path& host_path, std::filesystem::path* out) {
  const std::string host = Lower(host_path.generic_string());
  for (auto& t : g_targets) {
    const std::string rel = Lower(t.rel);
    if (host.size() <= rel.size() || host.compare(host.size() - rel.size(), rel.size(), rel) != 0 ||
        host[host.size() - rel.size() - 1] != '/')
      continue;
    std::call_once(g_once, [&] {
      const std::string root = host_path.generic_string();
      Prepare(std::filesystem::path(root.substr(0, root.size() - rel.size() - 1)));
    });
    if (!g_ready || !t.built) return false;
    *out = t.out;
    return true;
  }
  return false;
}

/*
 * The executable keeps a table of SHA-1 hashes of some disc files (name, NUL, 20 bytes), and the engine checks
 * those files against it when it reads them: a mismatch is the "disc error" screen (seen on the console 01/12 with
 * the rebuilt files). Retail default.xex, table at 0x836DBA80. Only the files that zh/ replaces lose the check:
 * the first letter of their name in the table is changed, so the lookup finds no hash for them. Done before the
 * module starts, while the table is still plain data.
 */
struct HashEntry {
  uint32_t name_addr;
  const char* name;
  uint8_t sha1[20];
};
constexpr HashEntry kHashEntries[] = {
    {0x836DBA80, "coalesced_int.bin",
     {0xd5, 0x08, 0x51, 0xfd, 0x5d, 0x43, 0x6e, 0x21, 0x66, 0x14, 0x03, 0xf1, 0x30, 0x9f, 0x71, 0x0c, 0xa6, 0xf1, 0xd2, 0x89}},
    {0x836DBC99, "wgame.xxx",
     {0x15, 0x88, 0x77, 0x86, 0x83, 0x70, 0x0a, 0xa8, 0x22, 0x8d, 0x8b, 0xc4, 0x08, 0x00, 0xa5, 0xd5, 0x2c, 0x8c, 0xdd, 0x19}},
    // zh5 (02/12): Engine.xxx also cooks EngineFonts.SmallFont (it loads first, so that copy is the one drawn)
    {0x836DBB35, "engine.xxx",
     {0xd0, 0xc2, 0x9e, 0x3c, 0x53, 0xb4, 0x64, 0x34, 0xb2, 0xa1, 0xd5, 0x41, 0xbb, 0xa5, 0xf7, 0xba, 0x3e, 0x75, 0x1d, 0xe9}},
    // listed twice in the table, same hash (Startup_int and sent1a_cin_intro_LOC_int are not listed)
    {0x836DBD02, "onlinesubsystemlive_loc_int.xxx",
     {0x1d, 0x10, 0xb5, 0xed, 0x21, 0x07, 0xe1, 0xb0, 0xb8, 0x88, 0xa2, 0xca, 0xa3, 0xb2, 0xfc, 0xcf, 0xe7, 0x0a, 0xf5, 0x45}},
    {0x836DBD36, "onlinesubsystemlive_loc_int.xxx",
     {0x1d, 0x10, 0xb5, 0xed, 0x21, 0x07, 0xe1, 0xb0, 0xb8, 0x88, 0xa2, 0xca, 0xa3, 0xb2, 0xfc, 0xcf, 0xe7, 0x0a, 0xf5, 0x45}},
};

}  // namespace

// Called from OnConfigurePaths with the folder of the NRO.
void Install(const std::filesystem::path& package) {
  g_package = package;
  rex::filesystem::g_host_path_redirect = &Redirect;
}

// Called from OnPreLaunchModule: builds zh/ now if the file tree has not asked yet, and when the Chinese files are
// on, turns off the executable's hash check for the files they replace.
void PrepareModule(rex::memory::Memory* memory, const std::filesystem::path& game_root) {
  std::call_once(g_once, [&] { Prepare(game_root); });
  if (!g_ready || !memory) return;
  for (const auto& e : kHashEntries) {
    const size_t len = std::strlen(e.name);
    bool replaced = false;
    for (const auto& t : g_targets) {
      const std::string base = Lower(std::filesystem::path(t.rel).filename().string());
      replaced = replaced || (t.built && base == e.name);
    }
    if (!replaced) continue;
    auto* p = memory->TranslateVirtual<uint8_t*>(e.name_addr);
    if (!p || std::memcmp(p, e.name, len + 1) != 0 || std::memcmp(p + len + 1, e.sha1, 20) != 0) {
      REXLOG_WARN("xmow zh: hash table entry for {} not found at {:08X}; left as it is", e.name, e.name_addr);
      continue;
    }
    p[0] = '_';
    REXLOG_INFO("xmow zh: hash check off for {}", e.name);
  }
}

}  // namespace xmow_zh
