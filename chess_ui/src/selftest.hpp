#pragma once

#include <memory>

namespace ui
{

class App;

// Scripted UI test driven by synthetic Dear ImGui input events. Exercises the
// real widgets (drag & drop, click-click moves, promotion popup, shortcuts,
// engine moves) without needing a human at the desktop.
class SelfTest
{
  public:
    SelfTest();
    ~SelfTest();

    // Call between the platform backend's NewFrame and ImGui::NewFrame.
    // Returns false once the script has finished.
    bool step(App& app);
    [[nodiscard]] bool passed() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ui
