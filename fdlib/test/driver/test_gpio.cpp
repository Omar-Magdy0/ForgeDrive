#include "Gpio.h"
#include <catch2/catch_test_macros.hpp>
#include <thread>

namespace {
unsigned rises;
unsigned falls;
unsigned changes;
bool level;
}

void FdGpioInst_Event(Rise, OnChange)() { ++rises; }
void FdGpioInst_Event(Fall, OnChange)() { ++falls; }
void FdGpioInst_Event(Both, OnChange)() {
  ++changes;
  level = Fd::Both::Read();
}

TEST_CASE("GPIO initial levels, output operations and direction checks") {
  REQUIRE(Fd::Plain::Read());
  REQUIRE_FALSE(Fd::Plain::Write(false));
  REQUIRE_FALSE(Fd::Plain::Set());
  REQUIRE_FALSE(Fd::Plain::Clear());
  REQUIRE_FALSE(Fd::Plain::Toggle());
  REQUIRE_FALSE(Fd::Plain::ChangeEvent(true));
  REQUIRE(Fd::Plain::Input(false));
  REQUIRE_FALSE(Fd::Plain::Read());
  REQUIRE(Fd::Enable::Read());
  REQUIRE_FALSE(Fd::Drain::Read());
  REQUIRE_FALSE(Fd::Enable::Input(false));
  REQUIRE(FdGpio_Clear(FdGpioInst_Enable));
  REQUIRE_FALSE(FdGpioInst_Read(Enable));
  REQUIRE(FdGpioInst_Set(Enable));
  REQUIRE(Fd::Enable::Toggle());
  REQUIRE_FALSE(Fd::Enable::Read());
  REQUIRE(Fd::Drain::Write(true));
  REQUIRE(Fd::Drain::Read());
  Fd::Drain::Deinit();
  REQUIRE_FALSE(Fd::Drain::Read());
  Fd::Enable::Init();
  REQUIRE(Fd::Enable::Read());
  REQUIRE_FALSE(FdGpio_Write(FdGpioInst_Count, true));
}

TEST_CASE("GPIO edge selection, masking and fresh initialization") {
  rises = falls = changes = 0;
  REQUIRE_FALSE(Fd::Both::ChangeEvent(true));
  REQUIRE(Fd::Both::Input(true));
  REQUIRE(changes == 0);
  Fd::Rise::Input(true);
  Fd::Rise::Init();
  Fd::Fall::Init();
  Fd::Both::Init();
  REQUIRE(Fd::Both::Read());
  for (bool high : {true, false, false, true, true}) {
    Fd::Rise::Input(high);
    Fd::Fall::Input(high);
    Fd::Both::Input(high);
  }
  REQUIRE(rises == 1);
  REQUIRE(falls == 1);
  REQUIRE(changes == 2);
  REQUIRE(level);
  REQUIRE(Fd::Both::ChangeEvent(false));
  Fd::Both::Input(false);
  REQUIRE_FALSE(Fd::Both::Read());
  REQUIRE(Fd::Both::ChangeEvent(true));
  Fd::Both::Input(false);
  REQUIRE(changes == 2);
  Fd::Both::Input(true);
  REQUIRE(changes == 3);
  Fd::Both::Deinit();
  Fd::Both::Input(false);
  REQUIRE_FALSE(Fd::Both::ChangeEvent(true));
  Fd::Both::Init();
  REQUIRE(changes == 3);
  Fd::Both::Deinit();
  Fd::Rise::Deinit();
  Fd::Fall::Deinit();
}

TEST_CASE("GPIO toggles and input callbacks are serialized across producers") {
  Fd::Drain::Init();
  Fd::Both::Input(false);
  Fd::Both::Init();
  changes = 0;
  auto run = [](unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
      Fd::Drain::Toggle();
      Fd::Both::Input(i & 1);
    }
  };
  std::thread first(run, 10001);
  std::thread second(run, 10000);
  first.join();
  second.join();
  REQUIRE(Fd::Drain::Read());
  REQUIRE(changes >= 10000);
  REQUIRE(level == Fd::Both::Read());
  REQUIRE(bool(changes & 1) == level);
  Fd::Both::Deinit();
  Fd::Drain::Deinit();
}
