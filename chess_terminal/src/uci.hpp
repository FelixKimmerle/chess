#pragma once

#include <iosfwd>
#include <string>
#include <string_view>

#include "chess/search.hpp"

namespace term
{

// Formats a score the way UCI expects it ("cp 34" / "mate -3").
std::string uci_score(int score);

// Runs the UCI protocol until "quit" or end of input. `first_line` is handled
// before reading from `in` (used when the interactive mode receives "uci").
int run_uci(std::istream& in, std::ostream& out, std::string_view first_line = {});

} // namespace term
