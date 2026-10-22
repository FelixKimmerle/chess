#pragma once

#include "render.hpp"

namespace term
{

// Human friendly REPL: play / analyse games against the engine in the terminal.
int run_interactive(const RenderOptions& options);

} // namespace term
