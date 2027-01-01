#pragma once
#include "machines/devcontainer.h"
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

/// What the editor says to the program docker, always as a list of arguments and never through a shell.
namespace next {

/// Labels of the containers and volumes of the editor. Nothing without the first one is ever touched.
constexpr const char* kProjectLabel = "nexteditor.project";
constexpr const char* kFileLabel = "nexteditor.file";
/// Number of the file, its Dockerfile and what was left away, to know if the container is older than they are.
constexpr const char* kStateLabel = "nexteditor.state";
/// The variable that all has that runs in a container for one terminal or run.
constexpr const char* kRunVariable = "NEXT_RUN";

using Arguments = std::vector<std::string>;
using Labels = std::vector<std::pair<std::string, std::string>>;

/// docker.exe of this computer, empty when it is not installed. Never a script, which would be read by a shell.
std::filesystem::path FindDocker();
/// The program that starts Docker, beside it. Empty when there is none.
std::filesystem::path FindDockerDesktop(const std::filesystem::path& docker);

struct DockerState {
    /// Why nothing can start in it, empty when it can.
    std::string problem;
    /// It is installed, and does not run.
    bool isStopped = false;
    /// The one that was looked at. All that follows names it, so that a change of the context meanwhile changes nothing.
    std::string context;
};
/// Can take seconds.
DockerState LookAtDocker(const std::filesystem::path& docker);
/// From the answer of "docker context inspect".
DockerState ReadDockerContext(const std::string& answer);

Arguments BuildArguments(const ContainerPlan& plan, const std::string& tag);
/// `usual` is the program of the image, for a file that keeps it.
Arguments CreateArguments(const ContainerPlan& plan, const std::string& image, const Labels& labels, const Arguments& usual);

/// Something that runs in a container that is there.
struct ContainerRun {
    std::string container;
    std::string user;
    std::string folder;
    std::map<std::string, std::string> variables;
    /// Name of the run, of letters and digits.
    std::string run;
    bool hasTerminal = false;
};
Arguments ExecArguments(const ContainerRun& run, const Arguments& program);
/// The shell of the user, as they have it after signing in.
Arguments ShellInContainer();
/// Ends all that these runs started, first gently and after 5 seconds for sure. With `andContainer` the container stops too when
/// no other run is in it.
Arguments StopArguments(const std::string& container, const std::vector<std::string>& runs, bool andContainer);

} // namespace next
