#pragma once
#include "platform/later.h"
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace next {

/// A picture on the GPU, with mipmaps so that thumbnails stay clean.
struct Picture {
    void* view = nullptr;
    int width = 0;
    int height = 0;
};

/// Span of the title bar, in pixels from its left edge, that belongs to a control and must not drag the window.
struct CaptionSpan {
    float from = 0;
    float to = 0;
};

/// Where a window is when it is not maximized, in pixels over all the screens, and if it is maximized there.
struct WindowPlace {
    bool operator==(const WindowPlace&) const = default;

    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    bool isMaximized = false;
};

/// The window, the graphics device and the ImGui backends. The only file that knows Windows and Direct3D.
class Host {
public:
    struct Options {
        int width = 1720;
        int height = 1000;
        /// Runs without showing the window, for captures and checks.
        bool hidden = false;
        /// 0 follows the scale of the monitor.
        float scale = 0;
        /// A hidden window that nobody hurries draws at the pace of a monitor.
        bool isPaced = false;
    };

    Host();
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    bool Open(const Options& options, const std::filesystem::path& icon);
    /// Runs until the window closes. Draws also while the window is being resized.
    void Run(const std::function<void()>& drawFrame);
    /// Closes the window, unless `mayClose` says that something has to be decided first.
    void RequestClose();
    void CloseNow();
    /// Asked before the window closes, by whatever way. Empty when it always may.
    std::function<bool()> mayClose;
    /// Name in the task bar.
    void SetTitle(const std::string& title) const;

    /// ID3D11Device and ID3D11DeviceContext, for the 3D views.
    void* Device() const;
    void* Context() const;

    /// Loads on first use and keeps the picture. Returns nullptr when the file cannot be read.
    const Picture* Load(const std::filesystem::path& file);
    /// If the picture is ready, or known to be broken. Loading a large one takes a moment.
    bool HasLoaded(const std::filesystem::path& file) const;
    /// Forgets a picture whose file changed. Not after it was drawn in the same frame.
    void Forget(const std::filesystem::path& file);
    /// Saves the frame that is being drawn once it is complete.
    void CaptureTo(std::filesystem::path file) { CaptureTo(std::move(file), {}); }
    /// The same for a part of the window. Without a size it is the whole window.
    struct Region {
        int x = 0, y = 0, width = 0, height = 0;
    };
    void CaptureTo(std::filesystem::path file, Region region);
    /// The same, given as rows of RGBA instead of a file.
    using PictureTaker = std::function<void(const unsigned char* pixels, int width, int height, int rowBytes)>;
    void Capture(PictureTaker taker, Region region);

    /// The number of the card that everything is made on. It grows when Windows resets the card, as it does when a program
    /// hangs it. What was made on the card before is lost then, and whoever made it has to make it again.
    static uint32_t Card();
    /// Goes through the same without a reset, for the checks.
    void LoseCard();

    /// Shows the dialog of Windows that chooses a file, and goes on drawing. The path is empty when the person gives up.
    void PickFile(Later<std::filesystem::path>& result, const wchar_t* name, const wchar_t* pattern) const;

    /// The same for any number of files, with patterns such as "*.png;*.jpg". Empty when the person gives up.
    void PickFiles(Later<std::vector<std::filesystem::path>>& result, const wchar_t* name, const wchar_t* patterns) const;
    /// Files and folders dropped on the window from the Explorer since the last call.
    std::vector<std::filesystem::path> TakeDropped();

    /// The same for a folder.
    void PickFolder(Later<std::filesystem::path>& result) const;

    /// Shows a folder in the Explorer of Windows.
    void OpenFolder(const std::filesystem::path& folder) const;
    /// Moves a file or folder to the Recycle Bin. A check deletes it, to leave nothing in the bin of the person.
    /// Returns what went wrong, empty when nothing did.
    std::string MoveToBin(const std::filesystem::path& path) const;
    std::string GraphicsCard() const;

    /// Puts back an arrangement of the panels, before the next frame begins.
    void RestoreLayout(std::string layout);

    void SetCaption(float height, std::vector<CaptionSpan> controls);
    void Minimize();
    void ToggleMaximize();
    bool IsMaximized() const;
    bool IsMinimized() const;
    bool IsHidden() const;
    /// Goes on drawing for a moment also when the window is minimized. Any thread can call it.
    void Wake() const;
    /// Puts the window on the screen or takes it away, before the next frame. It goes on drawing while nobody sees it.
    void Show(bool on);
    /// Puts a window that is not on the screen yet where it was another time. When that screen is gone, it takes only the size.
    void PutAt(WindowPlace place);
    /// Nothing while the window is minimized or is not on the screen yet.
    std::optional<WindowPlace> Place() const;
    /// If this window has the keyboard. A hidden one of a check always does.
    bool IsFocused() const;
    /// A person works in it now. Never so for a check, which has no window.
    bool IsInUse() const { return !IsHidden() && IsFocused(); }
    /// The button of the window blinks in the task bar until the person comes, when they work in another one.
    void CallPerson() const;
    /// Puts the mouse at a point of the window.
    void MoveMouse(float x, float y);
    /// Keeps the mouse where it is and measures how much the hand moves, also beyond the edges of the screen.
    void HoldMouse(bool on);
    /// Movement of the mouse since the last call, in pixels, while it is held.
    struct Motion {
        float x = 0, y = 0;
    };
    Motion TakeMotion();
    float Scale() const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace next
