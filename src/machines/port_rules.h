#pragma once
#include "platform/json_text.h"
#include <optional>
#include <string>
#include <vector>

namespace next {

/// What happens when a port begins to listen in the container: it opens here and the person hears of it, it only opens, or nothing.
enum class PortNews { Tell, Silent, Ignore };

/// What a devcontainer.json says of ports.
struct PortRules {
    struct Forward {
        unsigned short inside = 0;
        /// The wanted number here, which only appPort has another than the one inside.
        unsigned short here = 0;
    };
    struct Attributes {
        /// For the ports from the first to the last one.
        int first = 0, last = 65535;
        std::optional<std::string> label;
        std::optional<PortNews> news;
    };
    /// Opened from the start, also before something listens inside.
    std::vector<Forward> forwards;
    /// The first one that holds a port and has the value counts.
    std::vector<Attributes> attributes;
    Attributes others;

    /// Takes forwardPorts, appPort, portsAttributes and otherPortsAttributes of one source: first the label of the image, then the file,
    /// which has the last word. What does nothing here, such as the port of another service, goes to `notUsed`.
    void Add(const Json& source, std::vector<std::string>& notUsed);
    std::string LabelOf(int port) const;
    PortNews NewsOf(int port) const;
};

} // namespace next
