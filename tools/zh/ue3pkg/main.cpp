// ue3pkg: read Xbox 360 UE3 (v568) cooked packages: decompress, list and dump exports.
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
extern "C" {
#include "mspack.h"
#include "lzx.h"
}
using Buf = std::vector<uint8_t>;

// ---------- LZX via libmspack ----------
struct MemFile { uint8_t* p; size_t size; size_t off; };
static int m_read(struct mspack_file* f, void* b, int n) {
  MemFile* m = (MemFile*)f; size_t r = m->size - m->off; size_t t = std::min((size_t)n, r);
  memcpy(b, m->p + m->off, t); m->off += t; return (int)t;
}
static int m_write(struct mspack_file* f, void* b, int n) {
  MemFile* m = (MemFile*)f; size_t r = m->size - m->off; size_t t = std::min((size_t)n, r);
  memcpy(m->p + m->off, b, t); m->off += t; return (int)t;
}
static void* m_alloc(struct mspack_system*, size_t n) { return calloc(n, 1); }
static void m_free(void* p) { free(p); }
static void m_copy(void* s, void* d, size_t n) { memcpy(d, s, n); }

static bool lzx_block(const uint8_t* src, size_t slen, uint8_t* dst, size_t dlen, int wbits) {
  mspack_system sys; memset(&sys, 0, sizeof sys);
  sys.read = m_read; sys.write = m_write; sys.alloc = m_alloc; sys.free = m_free; sys.copy = m_copy;
  MemFile in{(uint8_t*)src, slen, 0}, out{dst, dlen, 0};
  lzxd_stream* z = lzxd_init(&sys, (mspack_file*)&in, (mspack_file*)&out, wbits, 0, 0x8000, (off_t)dlen, 0);
  if (!z) return false;
  int r = lzxd_decompress(z, (off_t)dlen);
  lzxd_free(z);
  return r == MSPACK_ERR_OK;
}

// One compressed block = series of frames: [u16be size] or [0xFF u16be unc u16be size], payload.
static bool xmem_block(const uint8_t* src, size_t slen, uint8_t* dst, size_t dlen) {
  Buf cat; size_t pos = 0;
  while (pos + 2 <= slen) {
    size_t comp;
    if (src[pos] == 0xFF) { if (pos + 5 > slen) break; comp = (src[pos+3] << 8) | src[pos+4]; pos += 5; }
    else { comp = (src[pos] << 8) | src[pos+1]; pos += 2; }
    if (comp == 0 || pos + comp > slen) break;
    cat.insert(cat.end(), src + pos, src + pos + comp); pos += comp;
  }
  cat.resize(cat.size() + 16, 0);
  return lzx_block(cat.data(), cat.size(), dst, dlen, 17);
}

// ---------- helpers ----------
static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0]<<24 | p[1]<<16 | p[2]<<8 | p[3]; }
static void put32(uint8_t* p, uint32_t v) { p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }

struct Rd {
  const Buf& b; size_t pos;
  bool bad = false;
  Rd(const Buf& b_, size_t p = 0) : b(b_), pos(p) {}
  uint32_t u32() { if (pos + 4 > b.size()) { bad = true; return 0; } uint32_t v = be32(&b[pos]); pos += 4; return v; }
  int32_t i32() { return (int32_t)u32(); }
  uint64_t u64() { uint64_t h = u32(); return h << 32 | u32(); }
  void skip(size_t n) { pos += n; if (pos > b.size()) bad = true; }
  std::string str() {
    int32_t n = i32(); std::string s;
    if (bad || n == 0) return s;
    if (n > 0) { if (pos + n > b.size()) { bad = true; return s; } s.assign((const char*)&b[pos], n - 1); pos += n; return s; }
    n = -n; if (pos + 2 * (size_t)n > b.size()) { bad = true; return s; }
    for (int i = 0; i < n - 1; i++) {
      unsigned c = b[pos + 2*i] << 8 | b[pos + 2*i + 1];
      if (c < 0x80) s += (char)c;
      else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 0x3F)); }
      else { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | ((c >> 6) & 0x3F)); s += (char)(0x80 | (c & 0x3F)); }
    }
    pos += 2 * n; return s;
  }
};

struct Chunk { uint32_t uo, us, co, cs; };
struct Summary {
  uint32_t tag=0; int ver=0, lic=0; uint32_t hdrSize=0; std::string folder; uint32_t pkgFlags=0;
  uint32_t nameCount=0, nameOff=0, expCount=0, expOff=0, impCount=0, impOff=0, depOff=0;
  uint8_t guid[16]={}; uint32_t genCount=0, engine=0, cooked=0, compFlags=0;
  size_t chunkCountPos=0; std::vector<Chunk> chunks; size_t chunkEnd=0; uint32_t pkgSource=0; bool ok=false;
};
static Summary parse_summary(const Buf& b) {
  Summary s; Rd r(b);
  s.tag = r.u32(); if (s.tag != 0x9E2A83C1) return s;
  uint32_t v = r.u32(); s.ver = v & 0xFFFF; s.lic = v >> 16;
  s.hdrSize = r.u32(); s.folder = r.str(); s.pkgFlags = r.u32();
  s.nameCount = r.u32(); s.nameOff = r.u32(); s.expCount = r.u32(); s.expOff = r.u32();
  s.impCount = r.u32(); s.impOff = r.u32(); s.depOff = r.u32();
  if (r.bad || r.pos + 16 > b.size()) return s;
  memcpy(s.guid, &b[r.pos], 16); r.skip(16);
  s.genCount = r.u32(); r.skip(12 * (size_t)s.genCount);
  s.engine = r.u32(); s.cooked = r.u32(); s.compFlags = r.u32();
  s.chunkCountPos = r.pos; uint32_t n = r.u32();
  if (n > 100000) return s;
  for (uint32_t i = 0; i < n && !r.bad; i++) { Chunk c; c.uo = r.u32(); c.us = r.u32(); c.co = r.u32(); c.cs = r.u32(); s.chunks.push_back(c); }
  s.chunkEnd = r.pos; s.pkgSource = r.u32();
  s.ok = !r.bad; return s;
}

static bool read_file(const char* path, Buf& out) {
  FILE* f = fopen(path, "rb"); if (!f) return false;
  fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
  out.resize(n); bool ok = fread(out.data(), 1, n, f) == (size_t)n; fclose(f); return ok;
}
static bool write_file(const char* path, const uint8_t* d, size_t n) {
  FILE* f = fopen(path, "wb"); if (!f) return false;
  bool ok = fwrite(d, 1, n, f) == n; fclose(f); return ok;
}

// Returns fully decompressed package image.
static bool decompress(const Buf& raw, const Summary& s, Buf& out, std::string& err) {
  if (s.chunks.empty() || s.compFlags == 0) { out = raw; return true; }
  if (!(s.compFlags & 4)) { err = "unsupported compression flags " + std::to_string(s.compFlags); return false; }
  uint64_t total = 0; for (auto& c : s.chunks) total = std::max<uint64_t>(total, (uint64_t)c.uo + c.us);
  uint32_t hdrLen = s.chunks[0].uo;
  for (auto& c : s.chunks) hdrLen = std::min(hdrLen, c.uo);
  out.assign(total, 0);
  // Rebuilt summary: original bytes up to chunk count, count = 0, compression flags = 0, then tail fields.
  size_t head = s.chunkCountPos + 4;
  if (head > hdrLen || s.chunkEnd + (hdrLen - head) > raw.size()) { err = "bad summary size"; return false; }
  memcpy(out.data(), raw.data(), s.chunkCountPos);
  put32(&out[s.chunkCountPos - 4], 0);       // CompressionFlags = 0
  put32(&out[s.chunkCountPos], 0);           // chunk count = 0
  memcpy(&out[head], &raw[s.chunkEnd], hdrLen - head);
  for (size_t i = 0; i < s.chunks.size(); i++) {
    const Chunk& c = s.chunks[i];
    if ((uint64_t)c.co + c.cs > raw.size()) { err = "chunk " + std::to_string(i) + " beyond file"; return false; }
    const uint8_t* p = &raw[c.co]; size_t avail = c.cs;
    if (avail < 16 || be32(p) != 0x9E2A83C1) { err = "chunk " + std::to_string(i) + " has no block header"; return false; }
    uint32_t bs = be32(p + 4), sumU = be32(p + 12);
    if (bs == 0 || bs > 0x100000) { err = "bad block size"; return false; }
    uint32_t nb = (sumU + bs - 1) / bs; size_t tp = 16, dp = 16 + (size_t)nb * 8;
    size_t uo = 0;
    for (uint32_t k = 0; k < nb; k++) {
      uint32_t cz = be32(p + tp + k*8), uz = be32(p + tp + k*8 + 4);
      if (dp + cz > avail || uo + uz > c.us) { err = "chunk " + std::to_string(i) + " block " + std::to_string(k) + " overflow"; return false; }
      if (!xmem_block(p + dp, cz, &out[c.uo + uo], uz)) { err = "LZX failed chunk " + std::to_string(i) + " block " + std::to_string(k); return false; }
      dp += cz; uo += uz;
    }
  }
  return true;
}

// ---------- package ----------
struct Imp { int pkg, cls, outer, name; int pkgN, clsN, nameN; };
struct Exp { int cls, super, outer, name, nameN, arch; uint64_t flags; int size, off; uint32_t expFlags, pkgFlags; };
struct Pkg {
  Summary s; Buf data; std::vector<std::string> names; std::vector<Imp> imps; std::vector<Exp> exps;
  std::string nm(int i, int n) const {
    std::string r = (i >= 0 && i < (int)names.size()) ? names[i] : "?name" + std::to_string(i);
    if (n > 0) r += "_" + std::to_string(n - 1);
    return r;
  }
  std::string path(int idx, int depth = 0) const {  // object reference -> full path
    if (idx == 0 || depth > 32) return "";
    int o, nI, nN;
    if (idx > 0) { if (idx > (int)exps.size()) return "?"; const Exp& e = exps[idx-1]; o = e.outer; nI = e.name; nN = e.nameN; }
    else { if (-idx > (int)imps.size()) return "?"; const Imp& e = imps[-idx-1]; o = e.outer; nI = e.name; nN = e.nameN; }
    std::string op = path(o, depth+1), n = nm(nI, nN);
    return op.empty() ? n : op + "." + n;
  }
  std::string clsName(int idx) const {
    if (idx == 0) return "Class";
    if (idx > 0 && idx <= (int)exps.size()) return nm(exps[idx-1].name, exps[idx-1].nameN);
    if (idx < 0 && -idx <= (int)imps.size()) return nm(imps[-idx-1].name, imps[-idx-1].nameN);
    return "?";
  }
};
static bool load(const char* path, Pkg& P, Summary* orig, std::string& err) {
  Buf raw; if (!read_file(path, raw)) { err = "cannot read file"; return false; }
  Summary s = parse_summary(raw); if (!s.ok) { err = "bad header"; return false; }
  if (orig) *orig = s;
  if (!decompress(raw, s, P.data, err)) return false;
  P.s = parse_summary(P.data); if (!P.s.ok) { err = "bad decompressed header"; return false; }
  Rd r(P.data, P.s.nameOff);
  for (uint32_t i = 0; i < P.s.nameCount; i++) { P.names.push_back(r.str()); r.u64(); if (r.bad) { err = "name table overrun"; return false; } }
  r.pos = P.s.impOff;
  for (uint32_t i = 0; i < P.s.impCount; i++) {
    Imp m; m.pkg = r.i32(); m.pkgN = r.i32(); m.cls = r.i32(); m.clsN = r.i32(); m.outer = r.i32(); m.name = r.i32(); m.nameN = r.i32();
    if (r.bad) { err = "import table overrun"; return false; } P.imps.push_back(m);
  }
  r.pos = P.s.expOff;
  for (uint32_t i = 0; i < P.s.expCount; i++) {
    Exp e; e.cls = r.i32(); e.super = r.i32(); e.outer = r.i32(); e.name = r.i32(); e.nameN = r.i32(); e.arch = r.i32();
    e.flags = r.u64(); e.size = r.i32(); e.off = r.i32(); e.expFlags = r.u32();
    uint32_t nc = r.u32(); if (nc > 4096) { err = "bad net object count at export " + std::to_string(i); return false; }
    r.skip(4 * (size_t)nc); r.skip(16); e.pkgFlags = r.u32();
    if (r.bad) { err = "export table overrun"; return false; } P.exps.push_back(e);
  }
  return true;
}

static bool ci_find(const std::string& h, const std::string& n) {
  if (n.empty()) return true;
  auto it = std::search(h.begin(), h.end(), n.begin(), n.end(), [](char a, char b){ return tolower((unsigned char)a) == tolower((unsigned char)b); });
  return it != h.end();
}
static bool ci_eq(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); i++) if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
  return true;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    fprintf(stderr, "usage:\n  ue3pkg info <pkg>\n  ue3pkg unpack <pkg> <out.bin>\n  ue3pkg exports <pkg> [filter]\n  ue3pkg dump <pkg> <exportIndexOrPath> <out.bin>\n");
    return 2;
  }
  std::string cmd = argv[1], err; Pkg P; Summary orig;
  if (!load(argv[2], P, &orig, err)) { fprintf(stderr, "error: %s\n", err.c_str()); return 1; }
  if (cmd == "info") {
    printf("file version %d, licensee %d, tag 0x%08X\n", P.s.ver, P.s.lic, P.s.tag);
    printf("package flags 0x%08X, folder '%s', header size %u\n", orig.pkgFlags, orig.folder.c_str(), orig.hdrSize);
    printf("names %u, imports %u, exports %u\n", P.s.nameCount, P.s.impCount, P.s.expCount);
    printf("name/import/export/depends offsets %u/%u/%u/%u (decompressed)\n", P.s.nameOff, P.s.impOff, P.s.expOff, P.s.depOff);
    printf("engine %u, cooked %u, generations %u\n", orig.engine, orig.cooked, orig.genCount);
    printf("compression flags %u (%s), chunks %zu\n", orig.compFlags, orig.compFlags & 4 ? "LZX" : orig.compFlags ? "other" : "none", orig.chunks.size());
    uint64_t cs = 0, us = 0; for (auto& c : orig.chunks) { cs += c.cs; us += c.us; }
    if (!orig.chunks.empty()) printf("chunk bytes: compressed %llu, uncompressed %llu; decompressed image %zu bytes\n", (unsigned long long)cs, (unsigned long long)us, P.data.size());
    for (size_t i = 0; i < orig.chunks.size() && i < 4; i++) printf("  chunk %zu: unc %u+%u comp %u+%u\n", i, orig.chunks[i].uo, orig.chunks[i].us, orig.chunks[i].co, orig.chunks[i].cs);
    return 0;
  }
  if (cmd == "unpack") {
    if (argc < 4) { fprintf(stderr, "need out.bin\n"); return 2; }
    if (!write_file(argv[3], P.data.data(), P.data.size())) { fprintf(stderr, "write failed\n"); return 1; }
    printf("wrote %zu bytes\n", P.data.size()); return 0;
  }
  if (cmd == "exports") {
    std::string f = argc > 3 ? argv[3] : ""; int shown = 0;
    for (size_t i = 0; i < P.exps.size(); i++) {
      const Exp& e = P.exps[i]; std::string full = P.path((int)i + 1), cn = P.clsName(e.cls);
      if (!f.empty() && !ci_find(full, f) && !ci_find(cn, f)) continue;
      std::string outer = P.path(e.outer);
      printf("%zu\t%s\t%s\t%s\t%d\t%d\n", i, P.nm(e.name, e.nameN).c_str(), cn.c_str(), outer.c_str(), e.off, e.size); shown++;
    }
    fprintf(stderr, "%d exports (index is 0-based)\n", shown); return 0;
  }
  if (cmd == "dump") {
    if (argc < 5) { fprintf(stderr, "need export and out.bin\n"); return 2; }
    std::string key = argv[3]; long idx = -1;
    bool num = !key.empty() && std::all_of(key.begin(), key.end(), ::isdigit);
    if (num) idx = atol(key.c_str());
    else {
      std::vector<long> m;
      for (size_t i = 0; i < P.exps.size(); i++) if (ci_eq(P.path((int)i + 1), key)) m.push_back(i);
      if (m.empty()) for (size_t i = 0; i < P.exps.size(); i++) if (ci_eq(P.nm(P.exps[i].name, P.exps[i].nameN), key)) m.push_back(i);
      if (m.size() != 1) { fprintf(stderr, "%zu matches for '%s'\n", m.size(), key.c_str()); for (size_t k = 0; k < m.size() && k < 8; k++) fprintf(stderr, "  %ld %s\n", m[k], P.path((int)m[k] + 1).c_str()); return 1; }
      idx = m[0];
    }
    if (idx < 0 || idx >= (long)P.exps.size()) { fprintf(stderr, "export index out of range\n"); return 1; }
    const Exp& e = P.exps[idx];
    if (e.off < 0 || e.size < 0 || (size_t)e.off + e.size > P.data.size()) { fprintf(stderr, "export data out of range (off %d size %d)\n", e.off, e.size); return 1; }
    if (!write_file(argv[4], &P.data[e.off], e.size)) { fprintf(stderr, "write failed\n"); return 1; }
    printf("export %ld %s: %d bytes at %d\n", idx, P.path((int)idx + 1).c_str(), e.size, e.off); return 0;
  }
  fprintf(stderr, "unknown command\n"); return 2;
}
