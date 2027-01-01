#pragma once
#include "machines/port_rules.h"
#include "platform/json_text.h"
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

/// Reads devcontainer.json as https://containers.dev says, and finds in it all that reaches out of the container. Nothing here starts a
/// program or asks the person: docs/specs/remote-machines.md, Containers.
namespace next {

/// The files of a project, the usual one first: .devcontainer/devcontainer.json, .devcontainer.json, .devcontainer/<name>/devcontainer.json.
std::vector<std::filesystem::path> FindDevcontainers(const std::filesystem::path& project);

/// What the text of a file means on this PC.
struct DevcontainerPlaces {
    std::filesystem::path project;
    std::filesystem::path file;
    /// The same one for this file in this project each time.
    std::string id;
    /// A variable of this PC, nothing when it is not set.
    std::function<std::optional<std::string>(const std::string& name)> variable;
};

/// Something that leaves the container. The person says yes to it or it does not happen.
struct ContainerReach {
    /// "sees a folder of this PC"
    std::string what;
    /// As the file has it, so no value of a variable is in it.
    std::string line;
    /// What it becomes here. An answer counts only for the same one.
    std::string value;
    bool isOfImage = false;
};

/// A command of the life of a container, as the file has it: a text for a shell, a list of arguments, or an object with some of both.
struct ContainerCommand {
    std::string name;
    Json command;
};

/// If a container gets the card of this PC. The larger one of two wins.
enum class CardUse { None, Optional, Needed };

struct ContainerPlan {
    /// Why it does not start, empty when it can.
    std::string problem;
    std::string name;
    std::string image;
    /// Empty when there is an image.
    std::filesystem::path dockerfile;
    std::filesystem::path context;
    std::string target;
    std::vector<std::string> buildArguments, cacheFrom, buildOptions;

    std::string workspaceFolder;
    /// For --mount. Empty when the file wants none.
    std::string workspaceMount;
    std::vector<std::string> mounts;
    std::map<std::string, std::string> containerEnv;
    /// Can have ${containerEnv:NAME}, which only the container knows. Null takes it away.
    std::map<std::string, std::optional<std::string>> remoteEnv;
    std::string containerUser, remoteUser;
    std::string userEnvProbe = "loginInteractiveShell";
    bool init = false, privileged = false, overrideCommand = true, stopsWithWindow = true;
    std::vector<std::string> capAdd, securityOpt, runArgs, entrypoints;
    CardUse card = CardUse::None;
    /// In the order in which they run.
    std::vector<ContainerCommand> commands;
    std::string waitFor = "updateContentCommand";

    PortRules ports;
    std::vector<ContainerReach> reaches;
    std::vector<std::string> features;
    std::vector<std::string> notUsed;
};

/// Which of what reaches out is left away.
struct ContainerWithout {
    bool ofFile = false;
    bool ofImage = false;
};

/// The file and the label devcontainer.metadata of its image as one. An empty label is one that is not known yet.
ContainerPlan ReadDevcontainer(const std::string& text, const std::string& label, const DevcontainerPlaces& places, ContainerWithout without = {});
/// Puts the variables of the container in the place of ${containerEnv:NAME}.
std::string WithContainerVariables(const std::string& text, const std::map<std::string, std::string>& variables);

} // namespace next
