#pragma once
#include "app/hands.h"
#include <string>
#include <vector>

namespace next {

class App;
class Host;

/// Plays steps given with --step, one after the other, to check the editor without a person:
///
///   run <command id>       run a command of the list
///   click, drag, key, type and the others of app/hands.h
///   wait <frames>
///   until <text>           wait until the state contains the text, or until a number is there with "name">=5, at most a minute
///   break <kind>           crash the editor: memory, exception, stack or abort
///   shot <file.png>        save the window
///   lose-card              do what a reset of the graphics card does to the window
///   state                  print the state as one line of JSON
///   names                  print the names that can be a place, as one line of JSON
class Driver {
public:
    explicit Driver(std::vector<std::string> steps);
    /// Call once per frame. Without a project there is no app, and `state` is what the "state" step prints. Closes the
    /// program after the last step, without asking about unsaved work.
    void Advance(Host& host, App* app, const std::string& state);

private:
    void Start(Host& host, App* app, const std::string& step, const std::string& state);

    std::vector<std::string> m_steps;
    Hands m_hands;
    size_t m_next = 0;
    int m_wait = 5;
    std::string m_until;
    double m_giveUp = 0;
};

} // namespace next
