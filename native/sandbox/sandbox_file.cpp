#include "sandbox_file.h"

#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <utility>
#include <vector>

namespace sandbox {
namespace {

constexpr uint32_t kMagic = 0x58425341u;        // "ASBX"
constexpr uint32_t kSectionInv = 0x54564E49u;   // "INVT"
constexpr uint32_t kSectionBulk = 0x4B4C5542u;  // "BULK"
constexpr uint32_t kSectionLogs = 0x53474F4Cu;  // "LOGS"
constexpr uint32_t kSectionExcv = 0x56435845u;  // "EXCV"
constexpr uint32_t kSectionTunn = 0x4E4E5554u;  // "TUNN"
constexpr uint32_t kSectionSupp = 0x50505553u;  // "SUPP"
constexpr uint32_t kMaxSections = 4096;

constexpr std::size_t kInvRecordSize = 8;      // material u32 + count u32
constexpr std::size_t kBulkRecordSize = 48;    // body, kind, loose, pad, material, amount, nx, ny, nz, height
constexpr std::size_t kLogRecordSize = 84;     // body, state, pad x2, radius, length, a x4, b x4
constexpr std::size_t kExcvRecordSize = 44;    // body, pad x3, nx, ny, nz, depth, radius
constexpr std::size_t kTunnRecordSize = 52;    // body, ore, pad x2, nx, ny, nz, height, radius, collapse
constexpr std::size_t kSuppRecordSize = 76;    // body, pad x3, a x4, b x4, radius

void putU8(std::string& b, uint8_t v) { b.push_back(static_cast<char>(v)); }
void putU16(std::string& b, uint16_t v) {
  const char bytes[2] = { static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff) };
  b.append(bytes, 2);
}
void putU32(std::string& b, uint32_t v) {
  char bytes[4];
  for (int i = 0; i < 4; i++) bytes[i] = static_cast<char>((v >> (8 * i)) & 0xff);
  b.append(bytes, 4);
}
void putDouble(std::string& b, double v) {
  uint64_t bits = 0;
  std::memcpy(&bits, &v, sizeof bits);
  char bytes[8];
  for (int i = 0; i < 8; i++) bytes[i] = static_cast<char>((bits >> (8 * i)) & 0xff);
  b.append(bytes, 8);
}

class Reader {
 public:
  Reader(const char* data, std::size_t size) : data_(data), size_(size) {}
  bool u8(uint8_t& out) {
    if (pos_ + 1 > size_) return false;
    out = static_cast<uint8_t>(data_[pos_++]);
    return true;
  }
  bool u16(uint16_t& out) {
    if (pos_ + 2 > size_) return false;
    uint16_t v = 0;
    for (int i = 0; i < 2; i++) v |= static_cast<uint16_t>(static_cast<uint8_t>(data_[pos_ + i])) << (8 * i);
    pos_ += 2;
    out = v;
    return true;
  }
  bool u32(uint32_t& out) {
    if (pos_ + 4 > size_) return false;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(static_cast<uint8_t>(data_[pos_ + i])) << (8 * i);
    pos_ += 4;
    out = v;
    return true;
  }
  bool f64(double& out) {
    if (pos_ + 8 > size_) return false;
    uint64_t bits = 0;
    for (int i = 0; i < 8; i++) bits |= static_cast<uint64_t>(static_cast<uint8_t>(data_[pos_ + i])) << (8 * i);
    pos_ += 8;
    std::memcpy(&out, &bits, sizeof out);
    return true;
  }
  // Returns a pointer to the next n bytes and moves past them, or nullptr if fewer than n bytes remain.
  const char* take(std::size_t n) {
    if (n > size_ - pos_) return nullptr;
    const char* p = data_ + pos_;
    pos_ += n;
    return p;
  }
  std::size_t left() const { return size_ - pos_; }

 private:
  const char* data_;
  std::size_t size_;
  std::size_t pos_ = 0;
};

bool fail(std::string* error, const std::string& msg) {
  if (error) *error = msg;
  return false;
}

bool finiteDirection(double nx, double ny, double nz) {
  return std::isfinite(nx) && std::isfinite(ny) && std::isfinite(nz) && (nx * nx + ny * ny + nz * nz) > 1e-12;
}

bool finiteAnchor(double nx, double ny, double nz, double height) {
  return finiteDirection(nx, ny, nz) && std::isfinite(height);
}

bool validMaterialValue(uint32_t v) { return v <= static_cast<uint32_t>(Material::IronOre); }

bool readAnchor(Reader& s, PlanetAnchor& a) {
  return s.f64(a.nx) && s.f64(a.ny) && s.f64(a.nz) && s.f64(a.height);
}

bool saveSandboxFileImpl(const std::string& path, const WorldAdapter& world, const EditStore& store,
                         const Inventory* inventory, std::string* error) {
  if (error) error->clear();
  const std::vector<BulkEdit> bulkRecords = store.bulkRecords(world);
  const std::vector<LogRecord> allLogs = store.logRecords(world);
  const std::vector<ExcavationRecord> allExcavations = store.excavationRecords(world);
  const std::vector<SupportBeam> beams = store.supportBeams(world);
  std::vector<LogRecord> logs;
  std::vector<ExcavationRecord> shafts;
  std::vector<ExcavationRecord> nodes;
  for (const LogRecord& l : allLogs) {
    if (l.state == LogState::Static) logs.push_back(l);
  }
  for (const ExcavationRecord& e : allExcavations) {
    if (e.kind == static_cast<uint8_t>(ExcavationKind::Shaft)) shafts.push_back(e);
    else if (e.kind == static_cast<uint8_t>(ExcavationKind::Tunnel)) nodes.push_back(e);
  }
  const std::size_t counts[] = { bulkRecords.size(), logs.size(), shafts.size(), nodes.size(), beams.size() };
  for (std::size_t c : counts) {
    if (c > (std::numeric_limits<uint32_t>::max)()) return fail(error, "too many records");
  }

  std::string invt;
  if (inventory != nullptr) {
    putU32(invt, static_cast<uint32_t>(InventorySlots));
    putU32(invt, static_cast<uint32_t>(inventory->selected()));
    for (int i = 0; i < InventorySlots; i++) {
      const ItemStack& s = inventory->stack(i);
      putU32(invt, static_cast<uint32_t>(s.material));
      putU32(invt, s.count);
    }
  }

  std::string bulk;
  putU32(bulk, static_cast<uint32_t>(bulkRecords.size()));
  for (const BulkEdit& e : bulkRecords) {
    putU8(bulk, e.body);
    putU8(bulk, static_cast<uint8_t>(e.kind));
    putU8(bulk, e.loose ? 1u : 0u);
    putU8(bulk, 0);
    putU32(bulk, static_cast<uint32_t>(e.material));
    putDouble(bulk, e.amount);
    putDouble(bulk, e.anchor.nx);
    putDouble(bulk, e.anchor.ny);
    putDouble(bulk, e.anchor.nz);
    putDouble(bulk, e.anchor.height);
  }

  std::string logData;
  putU32(logData, static_cast<uint32_t>(logs.size()));
  for (const LogRecord& l : logs) {
    putU8(logData, l.body);
    putU8(logData, static_cast<uint8_t>(LogState::Static));
    putU8(logData, 0);
    putU8(logData, 0);
    putDouble(logData, l.radius);
    putDouble(logData, l.length);
    putDouble(logData, l.a.nx);
    putDouble(logData, l.a.ny);
    putDouble(logData, l.a.nz);
    putDouble(logData, l.a.height);
    putDouble(logData, l.b.nx);
    putDouble(logData, l.b.ny);
    putDouble(logData, l.b.nz);
    putDouble(logData, l.b.height);
  }

  std::string excv;
  putU32(excv, static_cast<uint32_t>(shafts.size()));
  for (const ExcavationRecord& n : shafts) {
    putU8(excv, n.body);
    putU8(excv, 0);
    putU16(excv, 0);
    putDouble(excv, n.nx);
    putDouble(excv, n.ny);
    putDouble(excv, n.nz);
    putDouble(excv, n.depth);
    putDouble(excv, n.radius);
  }

  std::string tunn;
  putU32(tunn, static_cast<uint32_t>(nodes.size()));
  for (const ExcavationRecord& n : nodes) {
    putU8(tunn, n.body);
    putU8(tunn, n.ore);
    putU16(tunn, 0);
    putDouble(tunn, n.nx);
    putDouble(tunn, n.ny);
    putDouble(tunn, n.nz);
    putDouble(tunn, n.height);
    putDouble(tunn, n.radius);
    putDouble(tunn, n.collapse);
  }

  std::string supp;
  putU32(supp, static_cast<uint32_t>(beams.size()));
  for (const SupportBeam& s : beams) {
    putU8(supp, s.body);
    putU8(supp, 0);
    putU16(supp, 0);
    putDouble(supp, s.a.nx);
    putDouble(supp, s.a.ny);
    putDouble(supp, s.a.nz);
    putDouble(supp, s.a.height);
    putDouble(supp, s.b.nx);
    putDouble(supp, s.b.ny);
    putDouble(supp, s.b.nz);
    putDouble(supp, s.b.height);
    putDouble(supp, s.radius);
  }

  std::vector<std::pair<uint32_t, const std::string*>> sections;
  if (inventory != nullptr) sections.emplace_back(kSectionInv, &invt);
  sections.emplace_back(kSectionBulk, &bulk);
  sections.emplace_back(kSectionLogs, &logData);
  sections.emplace_back(kSectionExcv, &excv);
  sections.emplace_back(kSectionTunn, &tunn);
  sections.emplace_back(kSectionSupp, &supp);

  std::string file;
  putU32(file, kMagic);
  putU32(file, SandboxFileVersion);
  putU32(file, static_cast<uint32_t>(sections.size()));
  for (const auto& sec : sections) {
    if (sec.second->size() > (std::numeric_limits<uint32_t>::max)()) return fail(error, "section too large");
    putU32(file, sec.first);
    putU32(file, static_cast<uint32_t>(sec.second->size()));
    file.append(*sec.second);
  }

  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return fail(error, "cannot open '" + path + "' for writing");
  out.write(file.data(), static_cast<std::streamsize>(file.size()));
  out.flush();
  if (!out) return fail(error, "cannot write '" + path + "'");
  return true;
}

bool loadSandboxFileImpl(const std::string& path, const WorldAdapter& world, EditStore& store, Inventory* inventory,
                         SandboxSaveStats* stats, std::string* error) {
  if (error) error->clear();
  if (stats) *stats = SandboxSaveStats{};
  std::ifstream in(path, std::ios::binary);
  if (!in) return fail(error, "cannot open '" + path + "'");
  std::string file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (!in.good() && !in.eof()) return fail(error, "cannot read '" + path + "'");
  Reader r(file.data(), file.size());
  uint32_t magic = 0, version = 0, sections = 0;
  if (!r.u32(magic) || !r.u32(version) || !r.u32(sections)) return fail(error, "short header");
  if (magic != kMagic) return fail(error, "not a sandbox file");
  if (version == 0 || version > SandboxFileVersion) return fail(error, "unsupported sandbox file version");
  if (sections > kMaxSections) return fail(error, "too many sections");

  std::vector<BulkEdit> bulk;
  std::vector<LogRecord> logs;
  std::vector<ExcavationRecord> shafts;
  std::vector<ExcavationRecord> nodes;
  std::vector<SupportBeam> beams;
  bool invPresent = false;
  std::array<ItemStack, InventorySlots> invSlots{};
  int invSelected = 0;

  for (uint32_t i = 0; i < sections; i++) {
    uint32_t tag = 0, bytes = 0;
    if (!r.u32(tag) || !r.u32(bytes)) return fail(error, "short section header");
    const char* payload = r.take(bytes);
    if (payload == nullptr) return fail(error, "section runs past the end of the file");
    if (tag == kSectionInv) {
      Reader s(payload, bytes);
      uint32_t slotCount = 0, selected = 0;
      if (!s.u32(slotCount) || !s.u32(selected)) return fail(error, "short INVT section");
      if (slotCount != static_cast<uint32_t>(InventorySlots)) return fail(error, "bad INVT slot count");
      if (selected >= static_cast<uint32_t>(HotbarSlots)) return fail(error, "bad INVT selected slot");
      if (s.left() != static_cast<std::size_t>(InventorySlots) * kInvRecordSize) {
        return fail(error, "bad INVT section size");
      }
      for (int k = 0; k < InventorySlots; k++) {
        uint32_t material = 0, count = 0;
        if (!s.u32(material) || !s.u32(count)) return fail(error, "short INVT record");
        if (!validMaterialValue(material) || count > MaxStack) return fail(error, "bad INVT record");
        if (count > 0 && material == static_cast<uint32_t>(Material::None)) return fail(error, "bad INVT record");
        ItemStack stack;
        if (count > 0) {
          stack.material = static_cast<Material>(material);
          stack.count = count;
        }
        invSlots[static_cast<std::size_t>(k)] = stack;
      }
      if (s.left() != 0) return fail(error, "bad INVT section size");
      invPresent = true;
      invSelected = static_cast<int>(selected);
    } else if (tag == kSectionBulk) {
      Reader s(payload, bytes);
      uint32_t count = 0;
      if (!s.u32(count)) return fail(error, "short BULK section");
      if (count > s.left() / kBulkRecordSize) return fail(error, "bad BULK record count");
      for (uint32_t k = 0; k < count; k++) {
        BulkEdit e;
        uint8_t body = 0, kind = 0, loose = 0, pad = 0;
        uint32_t material = 0;
        if (!s.u8(body) || !s.u8(kind) || !s.u8(loose) || !s.u8(pad) || !s.u32(material) || !s.f64(e.amount) ||
            !readAnchor(s, e.anchor)) {
          return fail(error, "short BULK record");
        }
        if (pad != 0 || (kind != static_cast<uint8_t>(EditKind::Removed) &&
                         kind != static_cast<uint8_t>(EditKind::Deposited)) ||
            (loose != 0 && loose != 1) || !validMaterialValue(material) ||
            !isBulk(static_cast<Material>(material)) || !std::isfinite(e.amount) || !(e.amount > 0.0) ||
            !finiteAnchor(e.anchor.nx, e.anchor.ny, e.anchor.nz, e.anchor.height)) {
          return fail(error, "bad BULK record");
        }
        e.body = body;
        e.kind = static_cast<EditKind>(kind);
        e.loose = loose != 0;
        e.material = static_cast<Material>(material);
        bulk.push_back(e);
      }
      if (s.left() != 0) return fail(error, "bad BULK section size");
    } else if (tag == kSectionLogs) {
      Reader s(payload, bytes);
      uint32_t count = 0;
      if (!s.u32(count)) return fail(error, "short LOGS section");
      if (count > s.left() / kLogRecordSize) return fail(error, "bad LOGS record count");
      for (uint32_t k = 0; k < count; k++) {
        LogRecord l;
        uint8_t body = 0, state = 0, pad0 = 0, pad1 = 0;
        if (!s.u8(body) || !s.u8(state) || !s.u8(pad0) || !s.u8(pad1) || !s.f64(l.radius) || !s.f64(l.length) ||
            !readAnchor(s, l.a) || !readAnchor(s, l.b)) {
          return fail(error, "short LOGS record");
        }
        if (pad0 != 0 || pad1 != 0 || state != static_cast<uint8_t>(LogState::Static) ||
            !std::isfinite(l.radius) || !(l.radius > 0.0) || !std::isfinite(l.length) || !(l.length > 0.0) ||
            !finiteAnchor(l.a.nx, l.a.ny, l.a.nz, l.a.height) ||
            !finiteAnchor(l.b.nx, l.b.ny, l.b.nz, l.b.height)) {
          return fail(error, "bad LOGS record");
        }
        l.body = body;
        l.state = LogState::Static;
        logs.push_back(l);
      }
      if (s.left() != 0) return fail(error, "bad LOGS section size");
    } else if (tag == kSectionExcv) {
      Reader s(payload, bytes);
      uint32_t count = 0;
      if (!s.u32(count)) return fail(error, "short EXCV section");
      if (count > s.left() / kExcvRecordSize) return fail(error, "bad EXCV record count");
      for (uint32_t k = 0; k < count; k++) {
        ExcavationRecord n;
        uint8_t body = 0, pad0 = 0;
        uint16_t pad1 = 0;
        if (!s.u8(body) || !s.u8(pad0) || !s.u16(pad1) || !s.f64(n.nx) || !s.f64(n.ny) || !s.f64(n.nz) ||
            !s.f64(n.depth) || !s.f64(n.radius)) {
          return fail(error, "short EXCV record");
        }
        if (pad0 != 0 || pad1 != 0 || !finiteDirection(n.nx, n.ny, n.nz) || !std::isfinite(n.depth) ||
            !(n.depth >= 0.0) || !std::isfinite(n.radius) || !(n.radius > 0.0)) {
          return fail(error, "bad EXCV record");
        }
        n.body = body;
        n.kind = static_cast<uint8_t>(ExcavationKind::Shaft);
        n.height = 0.0;
        n.collapse = 0.0;
        shafts.push_back(n);
      }
      if (s.left() != 0) return fail(error, "bad EXCV section size");
    } else if (tag == kSectionTunn) {
      Reader s(payload, bytes);
      uint32_t count = 0;
      if (!s.u32(count)) return fail(error, "short TUNN section");
      if (count > s.left() / kTunnRecordSize) return fail(error, "bad TUNN record count");
      for (uint32_t k = 0; k < count; k++) {
        ExcavationRecord n;
        uint8_t body = 0, ore = 0;
        uint16_t reserved = 0;
        if (!s.u8(body) || !s.u8(ore) || !s.u16(reserved)) return fail(error, "short TUNN record");
        n.body = body;
        n.ore = ore;
        n.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
        if (!s.f64(n.nx) || !s.f64(n.ny) || !s.f64(n.nz) || !s.f64(n.height) || !s.f64(n.radius) ||
            !s.f64(n.collapse)) {
          return fail(error, "short TUNN record");
        }
        if (reserved != 0 || !finiteAnchor(n.nx, n.ny, n.nz, n.height) || !std::isfinite(n.radius) ||
            !(n.radius > 0.0) || !std::isfinite(n.collapse) || n.collapse < 0.0) {
          return fail(error, "bad TUNN record");
        }
        nodes.push_back(n);
      }
      if (s.left() != 0) return fail(error, "bad TUNN section size");
    } else if (tag == kSectionSupp) {
      Reader s(payload, bytes);
      uint32_t count = 0;
      if (!s.u32(count)) return fail(error, "short SUPP section");
      if (count > s.left() / kSuppRecordSize) return fail(error, "bad SUPP record count");
      for (uint32_t k = 0; k < count; k++) {
        SupportBeam b;
        uint8_t body = 0, pad0 = 0;
        uint16_t pad1 = 0;
        if (!s.u8(body) || !s.u8(pad0) || !s.u16(pad1)) return fail(error, "short SUPP record");
        b.body = body;
        if (!readAnchor(s, b.a) || !readAnchor(s, b.b) || !s.f64(b.radius)) {
          return fail(error, "short SUPP record");
        }
        if (pad0 != 0 || pad1 != 0 || !finiteAnchor(b.a.nx, b.a.ny, b.a.nz, b.a.height) ||
            !finiteAnchor(b.b.nx, b.b.ny, b.b.nz, b.b.height) || !std::isfinite(b.radius) || !(b.radius > 0.0)) {
          return fail(error, "bad SUPP record");
        }
        beams.push_back(b);
      }
      if (s.left() != 0) return fail(error, "bad SUPP section size");
    }
  }

  // All sections were checked. Apply inventory first, then records of this body; duplicates are skipped.
  if (invPresent) {
    if (stats) {
      stats->inventoryLoaded = true;
      for (const ItemStack& s : invSlots) {
        if (!s.empty()) stats->inventoryStacks++;
      }
    }
    if (inventory != nullptr && !inventory->restore(invSlots, invSelected)) {
      return fail(error, "bad INVT record");
    }
  }
  const uint8_t body = static_cast<uint8_t>(world.body());
  for (BulkEdit e : bulk) {
    if (e.body != body) continue;
    if (store.addBulk(world, e)) {
      if (stats) {
        stats->bulk++;
        if (e.loose) stats->loose++;
      }
    }
  }
  for (LogRecord l : logs) {
    if (l.body != body) continue;
    if (store.addLog(world, l) && stats) stats->logs++;
  }
  for (ExcavationRecord s : shafts) {
    if (s.body != body) continue;
    if (store.addExcavation(world, s) && stats) stats->shafts++;
  }
  for (ExcavationRecord n : nodes) {
    if (n.body != body) continue;
    if (store.addTunnelNode(world, n) && stats) stats->tunnels++;
  }
  for (SupportBeam b : beams) {
    if (b.body != body) continue;
    if (store.addSupportBeam(world, b) && stats) stats->supports++;
  }
  return true;
}

}  // namespace

bool saveSandboxFile(const std::string& path, const WorldAdapter& world, const EditStore& store,
                     std::string* error) {
  return saveSandboxFileImpl(path, world, store, nullptr, error);
}

bool saveSandboxFile(const std::string& path, const WorldAdapter& world, const EditStore& store,
                     const Inventory& inventory, std::string* error) {
  return saveSandboxFileImpl(path, world, store, &inventory, error);
}

bool loadSandboxFile(const std::string& path, const WorldAdapter& world, EditStore& store,
                     SandboxSaveStats* stats, std::string* error) {
  return loadSandboxFileImpl(path, world, store, nullptr, stats, error);
}

bool loadSandboxFile(const std::string& path, const WorldAdapter& world, EditStore& store, Inventory& inventory,
                     SandboxSaveStats* stats, std::string* error) {
  return loadSandboxFileImpl(path, world, store, &inventory, stats, error);
}

}  // namespace sandbox
