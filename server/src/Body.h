// Copyright (c) 2026 3body project contributors.
#pragma once

#include <cstdint>
#include <string>

#include "Vec2.h"

namespace threebody {

struct Body {
  std::uint32_t id{0};
  double mass{1.0};
  Vec2 pos{};
  Vec2 vel{};
  std::string color{"#7af"};
};

}  // namespace threebody
