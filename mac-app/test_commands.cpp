// Engine commands for the macOS build only; the iOS app does not contain them.
//
// "cmd <text>" in the input script (input_script.cpp) queues a command here, which the game's main
// thread runs at the start of its next frame:
//
//   mission <n>            open the title screen of mission 1 to 20, or 50 for Bloody Palace
//   room <n> [spawn]       go through a door to this room (the numbers of rom/room/st<n>.arc)
//   where                  print the mission, the room and the running scene
//   peek <hex> [words]     print guest memory; a leading * follows a pointer first
//   poke <hex> <hex>       store a word
//   hold <hex> <hex>       store a word every frame ("hold off" ends it)
//
// Addresses belong to default.xex 0.0.0.3 (title 434307DF, media 6729D527).

#include "dmc4_pch.h"

#include <cstdio>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {
std::mutex g_lock;
std::vector<std::string> g_commands;
std::vector<std::pair<std::string, uint32_t>> g_held;

constexpr uint32_t kArea = 0x82B84F4C;       // pointer to the scene manager (sArea)
constexpr uint32_t kMediator = 0x82B92A48;   // pointer to the story state (sMediator)
constexpr uint32_t kMissionTitle = 0x82B92FF8;  // class descriptor of the mission title screen

bool Readable(uint32_t address) {
  return address % 4 == 0 && ((address >= 0x40000000 && address < 0x80000000) ||
                              (address >= 0x82000000 && address < 0x83400000) ||
                              (address >= 0xA0000000 && address < 0xFFFF0000));
}

// "82B92A48", "*82B92A48+e0" or "**82B92A48+18+40": each * follows one pointer, after which the
// next offset is added. Returns 0 when a pointer on the way is not one.
uint32_t Resolve(uint8_t* base, const std::string& text) {
  size_t stars = text.find_first_not_of('*');
  if (stars == std::string::npos) return 0;
  std::istringstream parts(text.substr(stars));
  std::string part;
  uint32_t at = 0;
  for (size_t i = 0; std::getline(parts, part, '+'); ++i) {
    if (i > 0 && i <= stars) {
      if (!Readable(at)) return 0;
      at = REX_LOAD_U32(at);
    }
    at += static_cast<uint32_t>(std::strtoul(part.c_str(), nullptr, 16));
  }
  return Readable(at) ? at : 0;
}

void Run(PPCContext& ctx, uint8_t* base, const std::string& text) {
  std::istringstream words(text);
  std::string name;
  words >> name;
  const uint32_t area = REX_LOAD_U32(kArea);
  const uint32_t mediator = REX_LOAD_U32(kMediator);
  const uint32_t info = area ? REX_LOAD_U32(area + 14388) : 0;
  if (name == "mission" && area && mediator) {
    uint32_t number = 1;
    words >> number;
    if (number == 50) {
      REX_STORE_U32(mediator + 320, 2);
      REX_STORE_U32(mediator + 324, 0);
    }
    REX_STORE_U32(mediator + 224, number);
    const PPCContext saved = ctx;
    ctx.r1.u64 -= 512;
    ctx.r3.u64 = area;
    ctx.r4.u64 = kMissionTitle;
    REX_CALL_INDIRECT_FUNC(REX_LOAD_U32(REX_LOAD_U32(area) + 36));
    ctx = saved;
    std::fprintf(stderr, "test command: mission %u\n", number);
  } else if (name == "room" && info) {
    uint32_t number = 0, spawn = 0;
    words >> number >> spawn;
    REX_STORE_U32(info + 104, 1);
    REX_STORE_U32(info + 108, number);
    REX_STORE_U32(info + 112, spawn);
    REX_STORE_U8(info + 132, 1);
    std::fprintf(stderr, "test command: room %u, spawn %u\n", number, spawn);
  } else if (name == "where") {
    std::fprintf(stderr, "where: mission %u room %u next %u spawn %u scene %08X\n",
                 mediator ? REX_LOAD_U32(mediator + 224) : 0, info ? REX_LOAD_U32(info + 116) : 0,
                 info ? REX_LOAD_U32(info + 108) : 0, info ? REX_LOAD_U32(info + 112) : 0,
                 area ? REX_LOAD_U32(area + 14392) : 0);
  } else if (name == "peek") {
    std::string where;
    uint32_t count = 16;
    words >> where >> count;
    const uint32_t at = Resolve(base, where);
    if (!at) {
      std::fprintf(stderr, "peek %s: not readable\n", where.c_str());
      return;
    }
    for (uint32_t i = 0; i < count; ++i) {
      if (i % 8 == 0) std::fprintf(stderr, "%speek %08X:", i ? "\n" : "", at + 4 * i);
      std::fprintf(stderr, " %08X", REX_LOAD_U32(at + 4 * i));
    }
    std::fprintf(stderr, "\n");
  } else if (name == "poke" || name == "hold") {
    std::string where, value;
    words >> where >> value;
    if (where == "off") {
      g_held.clear();
      return;
    }
    const uint32_t word = static_cast<uint32_t>(std::strtoul(value.c_str(), nullptr, 16));
    if (name == "hold") {
      g_held.emplace_back(where, word);
    } else if (const uint32_t at = Resolve(base, where)) {
      REX_STORE_U32(at, word);
    }
  }
}
}  // namespace

void RunEngineCommand(const std::string& text) {
  std::lock_guard lock(g_lock);
  g_commands.push_back(text);
}

// The game's frame: everything the main loop does between two pictures.
REX_EXTERN(__imp__sub_82486398);
REX_HOOK_RAW(sub_82486398) {
  std::vector<std::string> commands;
  {
    std::lock_guard lock(g_lock);
    commands.swap(g_commands);
  }
  for (const std::string& text : commands) Run(ctx, base, text);
  for (const auto& [where, word] : g_held) {
    if (const uint32_t at = Resolve(base, where)) REX_STORE_U32(at, word);
  }
  __imp__sub_82486398(ctx, base);
}
