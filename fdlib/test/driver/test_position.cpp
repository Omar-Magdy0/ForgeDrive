#include "Encoder.h"
#include "Hall.h"
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <thread>
#include <utility>
#include <vector>

namespace {
std::vector<std::pair<uint8_t, uint8_t>> changes;
std::vector<uint16_t> indices;
}

void FdHallInst_Event(Rotor, OnChange)(uint8_t previous, uint8_t current) {
  changes.emplace_back(previous, current);
}

void FdEncoderInst_Event(Shaft, OnIndex)(uint16_t position) {
  indices.push_back(position);
  Fd::Shaft::Reference(0);
}

TEST_CASE("Hall observes startup, both directions and invalid states") {
  using Hall = Fd::Rotor;
  Hall::Deinit();
  changes.clear();
  REQUIRE(Hall::Input(5));
  Hall::Init();
  REQUIRE(Hall::Read() == 5);
  REQUIRE(changes.empty());
  uint8_t previous = 5;
  for (uint8_t state : {4, 6, 2, 3, 1, 5, 1, 3, 2, 6, 4, 5, 0, 7, 5}) {
    REQUIRE(Hall::Input(state));
    REQUIRE(Hall::Input(state));
    REQUIRE(Hall::Read() == state);
    REQUIRE(changes.back() == std::make_pair(previous, state));
    previous = state;
  }
  REQUIRE(changes.size() == 15);
  REQUIRE_FALSE(Hall::Input(8));
  Hall::ChangeEvent(false);
  Hall::Input(2);
  REQUIRE(FdHall_Read(FdHallInst_Rotor) == 2);
  Hall::ChangeEvent(true);
  Hall::Input(2);
  REQUIRE(changes.size() == 15);
  Hall::Input(3);
  REQUIRE(changes.back() == std::make_pair(uint8_t(2), uint8_t(3)));
  Hall::Deinit();
  Hall::Input(1);
  REQUIRE(changes.size() == 16);
}

TEST_CASE("Encoder wraps, reverses and references without stopping") {
  using Shaft = Fd::Shaft;
  indices.clear();
  Shaft::Init();
  Fd::Wheel::Init();
  REQUIRE_FALSE(Fd::Wheel::IndexEvent(true));
  REQUIRE_FALSE(Fd::Wheel::Index());
  REQUIRE(Shaft::Read() == 0);
  REQUIRE(Shaft::Move(-1));
  REQUIRE(Shaft::Read() == UINT16_MAX);
  REQUIRE(Shaft::Move(2));
  REQUIRE(Shaft::Read() == 1);
  Shaft::Reference(1234);
  REQUIRE(Shaft::Move(-10));
  REQUIRE(Shaft::Read() == 1224);
  REQUIRE(Shaft::Index());
  REQUIRE(indices == std::vector<uint16_t>{1224});
  REQUIRE(Shaft::Read() == 0);
  REQUIRE(Shaft::IndexEvent(false));
  REQUIRE(Shaft::Move(INT32_MIN));
  REQUIRE(Shaft::Index());
  REQUIRE(indices.size() == 1);
  REQUIRE(Shaft::IndexEvent(true));
  REQUIRE(Shaft::Move(INT32_MAX));
  REQUIRE(Shaft::Read() == UINT16_MAX);
  REQUIRE(Fd::Wheel::Read() == 0);
  Shaft::Deinit();
  REQUIRE_FALSE(Shaft::Index());
  REQUIRE_FALSE(Shaft::Move(1));
  Shaft::Init();
  REQUIRE(Shaft::Read() == 0);
}

TEST_CASE("Concurrent encoder reads see complete counts") {
  using Wheel = Fd::Wheel;
  Wheel::Init();
  Wheel::Reference(0x55aa);
  std::atomic<bool> stop{false};
  std::thread writer([&] {
    while (!stop.load()) {
      Wheel::Move(32768);
    }
  });
  bool valid = true;
  for (int i = 0; i < 10000; ++i) {
    const auto position = Wheel::Read();
    valid &= position == 0x55aa || position == 0xd5aa;
  }
  stop = true;
  writer.join();
  REQUIRE(valid);
}
