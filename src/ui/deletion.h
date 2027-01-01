#pragma once
#include "team_page/press_guard.h"
#include <memory>
#include <string>

namespace next {

class App;
class SharedDeletion;

/// The question before a file or a folder of the explorer is deleted. What the team shares can go for all of them or only here.
class Deletion {
public:
    void Ask(const App& app, std::string path);
    void Draw(App& app);

private:
    /// True when the question is answered.
    bool DrawButtons(App& app, bool isShared);

    /// Waits for the person to confirm. Empty when nothing does.
    std::string m_path;
    std::shared_ptr<SharedDeletion> m_shared;
    PressGuard m_guard;
    double m_askedAt = 0;
};

} // namespace next
