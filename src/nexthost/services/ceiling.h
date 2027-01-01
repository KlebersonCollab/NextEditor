#pragma once
#include "platform/json_text.h"
#include <cstdint>
#include <filesystem>
#include <string>

namespace next::services {

/// What a request takes: pictures, models, tokens or decisions, by its kind of work, and US$ when the service tells them.
struct Amount {
    double things = 0, dollars = 0;
};

/// What the editor used of each service in a week, and the most that the person lets it use. Counted here and not at the service, so
/// what others use with the same key is not in it. The host and each address for conversations count in the same file, which has
/// nothing of what was asked or answered. See docs/specs/ai-services.md, "A limit for the week".
class Ceiling {
public:
    /// Of a request that went out. It counts with the most that it can take until Settle, and also when that never comes.
    struct Held {
        std::string service = {}, kind = {};
        int64_t week = 0;
        Amount most = {};
        explicit operator bool() const { return week != 0; }
    };

    void Open(std::filesystem::path file) { m_file = std::move(file); }

    /// Why no request with so many things may go to this service now, in a sentence with the day when it begins anew.
    std::string WhyNot(const std::string& service, const std::string& name, const std::string& kind, double things, int64_t now) const;
    /// Counts it from now on, before it goes out. `held` stays empty when it may not, and the reason is the answer. Of its US$ nobody
    /// knows the most, so it holds those of the dearest answer of the week.
    std::string Take(const std::string& service, const std::string& name, const std::string& kind, double things, int64_t now, Held& held) const;
    /// What it took, in the place of the most. When that cannot be written the larger number stays. `held` is empty after it.
    void Settle(Held& held, Amount used) const;

    /// The most of a kind of work in a week, or of US$ with kDollars as the kind. Below 0 takes the limit away. Throws when it cannot.
    void SetLimit(const std::string& service, const std::string& kind, double most) const;
    /// {"limits": {service: {kind: 40}}, "weeks": {"1798412400": {service: {kind: {"things": 12, "dollars": 0.5}}}}, "week": 1798412400, "problem": ""}
    Json State(int64_t now) const;

private:
    std::filesystem::path m_file;
};

inline constexpr const char *kDollars = "dollars", *kCeilingFile = "ceiling.json";

} // namespace next::services
