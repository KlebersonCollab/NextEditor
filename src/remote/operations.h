#pragma once
#include "geometry/math3d.h"
#include "material/material_file.h"
#include "platform/json_text.h"
#include "scene/scene.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace next {

class App;
enum class LogLevel;

/// What an operation knows about the request. One that has to wait returns nothing, and is called again in the next frame.
struct RemoteCall {
    Json parameters;
    /// Who asks, for the log.
    std::string client;
    /// Frames and seconds since the first call.
    int frames = 0;
    double seconds = 0;
    /// Notes of the operation between two calls.
    Json notes = Json::object();
    /// Runs once when the request ends, also when it fails.
    std::function<void(App&)> cleanup;
    /// Gives what another part of the editor prepares, null while it is not ready.
    std::function<Json()> take;

    bool Has(const char* name) const { return parameters.contains(name) && !parameters[name].is_null(); }
    template <typename T>
    T Get(const char* name, T standard) const {
        return Has(name) ? parameters[name].get<T>() : standard;
    }
};

enum class RemoteEffect {
    /// Only looks.
    Reads,
    /// Changes the project. Waits while the hand of the person holds something.
    Changes,
    /// Needs the view of the scene for itself, so only one of them runs at a time.
    UsesView,
};

/// One thing that scripts and agents can ask for, declared once: the channel checks the parameters with it, and the
/// tools of the agents are made from it. What goes wrong is thrown as std::runtime_error, with a text that says what to do.
struct RemoteOperation {
    const char* name;
    /// For an agent that never saw the editor.
    const char* help;
    /// Properties of the parameters in the form of JSON Schema.
    const char* parameters;
    std::vector<std::string> required;
    RemoteEffect effect;
    std::function<std::optional<Json>(App&, RemoteCall&)> run;
    /// Only for the programs of the editor, so it is not in the list for the others.
    bool isInternal = false;
};

const std::vector<RemoteOperation>& RemoteOperations();
/// The same list for the programs outside: name, description, schema of the input, and if it only reads.
Json DescribeOperations();
/// Throws when a parameter is unknown, missing or of another type.
void CheckParameters(const RemoteOperation& operation, const Json& parameters);

// ─── The groups of the list ─────────────────────────────────────────────────

std::vector<RemoteOperation> EditorOperations();
std::vector<RemoteOperation> SceneOperations();
std::vector<RemoteOperation> MaterialOperations();
std::vector<RemoteOperation> NodeOperations();
std::vector<RemoteOperation> AnimationOperations();
std::vector<RemoteOperation> ImportOperations();
std::vector<RemoteOperation> PackageOperations();
std::vector<RemoteOperation> PictureOperations();
std::vector<RemoteOperation> DocumentOperations();
std::vector<RemoteOperation> SettingOperations();
std::vector<RemoteOperation> EngineOperations();
std::vector<RemoteOperation> WindowOperations();

// ─── Shared by them ─────────────────────────────────────────────────────────

/// Messages of the log from this number on, each one in a line of text.
Json MessagesSince(const App& app, long long number, LogLevel lowest, size_t limit);
/// The entity that a number, a name or a path such as "Lights / Sun" means. Throws when it is none, or more than one.
EntityId FindEntity(const Scene& scene, const Json& which);
/// Letters and digits in lower case, so that "sky_light" finds "Sky light".
std::string Plain(std::string_view name);
/// "a, b and c", for a message that lists what can be used.
std::string Listed(const std::vector<std::string>& names);
/// The file of a material by its path from the content, as it is or about to be made.
struct MaterialOnDisk {
    std::string path;
    std::filesystem::path file;
    bool exists = false;
    MaterialFile material;
};
/// Throws for a path that is not a material, for a file that cannot be read, and for a new one when it cannot be made.
MaterialOnDisk OpenMaterial(const App& app, const std::string& path, bool canMake);
/// Throws when the document of the material has changes that are not saved, because this would lose them.
void RefuseUnsaved(const App& app, const MaterialOnDisk& open);
void SaveMaterial(App& app, const MaterialOnDisk& open, const std::string& client);
/// Three numbers from a list. Throws with this name when it is something else.
std::array<float, 3> ThreeNumbers(const Json& value, const std::string& name);
/// Longest list whose meshes are read to tell their size. In a longer one that would take seconds.
inline constexpr size_t kMeasuredMeshes = 20;
/// "minimum", "maximum" and "size" of a box, in centimeters.
Json DescribeBox(Vec3 minimum, Vec3 maximum);

} // namespace next
