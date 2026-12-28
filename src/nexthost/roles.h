#pragma once
#include "nexthost/part.h"
#include <filesystem>
#include <vector>

namespace next {

/// Says who a process is, by what Windows knows of it: its program, how it was started, and by whom.
class RoleBook {
public:
    /// `editor` is the program whose windows this host serves. In a check, `takesHidden`, the ones that nobody sees count too.
    RoleBook(std::filesystem::path editor, bool takesHidden) : m_editor(std::move(editor)), m_takesHidden(takesHidden) {}
    ~RoleBook();
    RoleBook(const RoleBook&) = delete;
    RoleBook& operator=(const RoleBook&) = delete;

    HostRole RoleOf(unsigned long process) const;
    void Trust(unsigned long process, HostRole role);
    /// Lets go of the ones that ended.
    void LookAtEnded();

private:
    struct Trusted {
        unsigned long process = 0;
        HostRole role = HostRole::Agent;
        /// Held, so that Windows does not give its number to another program.
        void* handle = nullptr;
    };

    std::filesystem::path m_editor;
    bool m_takesHidden;
    std::vector<Trusted> m_trusted;
};

} // namespace next
