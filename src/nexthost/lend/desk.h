#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

/// Where the two parts of the host meet that lending needs: the one with the script and the one with the network. Both run on one thread.
namespace next::lend {

/// What the script of this PC can for somebody of the team.
struct Able {
    /// How many pictures it takes, 0 for words.
    std::vector<size_t> takes;
    /// Minutes that one run can take.
    double most = 0;
};

/// A run for somebody of the team. What it says can go to the PC of that person, so it has no path and nothing that the script said.
struct LentRun {
    enum class State {
        /// It never came on the card.
        None,
        Runs,
        Made,
        Failed,
    };
    struct File {
        std::filesystem::path path;
        /// Such as ".glb".
        std::string end;
        uint64_t size = 0;
    };
    State state = State::None;
    /// On the card until now, or until its end. All that it could take when its end is not known.
    double minutes = 0;
    /// The word of Uses::Line.
    std::string end = {};
    std::string why = {};
    std::vector<File> files = {};
};

/// Makes the runs, each known by a number that is never given twice.
class Maker {
public:
    virtual ~Maker() = default;
    /// Nothing while there is no script.
    virtual std::optional<Able> AbleNow() const = 0;
    /// How many are on the card or go on it before any that is lent.
    virtual size_t Ahead() const = 0;
    /// Starts it now, for at most so many minutes. Gives why it did not, empty when it did.
    virtual std::string MakeLent(long long number, const std::vector<std::filesystem::path>& pictures, const std::string& words, double most) = 0;
    virtual LentRun LookAtLent(long long number) const = 0;
    /// The runs that are wanted. Each other one is ended and deleted. Before the first call all of them stay.
    virtual void KeepLent(std::set<long long> wanted) = 0;
};

struct Desk {
    /// Null while the part with the script is not there.
    Maker* maker = nullptr;
};
inline Desk& TheDesk() {
    static Desk desk;
    return desk;
}

} // namespace next::lend
