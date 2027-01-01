#pragma once
#include <bitset>
#include <string>
#include <string_view>
#include <vector>

namespace next::team {

/// Which files of a project are assets: those that git ignores because of the lines for assets in the .gitignore of its folder, and that no
/// other line there names. It reads the lines as git does on Windows, where large and small letters are the same. A .gitignore further down is
/// not looked at.
class AssetRules {
public:
    /// Which lines name a path, or a folder that it is in. git looks at nothing below such a folder, so no later line brings a file there back.
    struct Named {
        bool byAssets = false, byOthers = false, byAll = false;
        bool IsAsset() const { return byAssets && byAll && !byOthers; }
    };

    explicit AssetRules(std::string_view gitignore = {});

    /// False when the part for assets is not there, or has no end. The project says nothing of assets then, as in an older branch.
    bool IsThere() const { return m_isThere; }
    /// `folder` is what is known of the folder that the path is in.
    Named Look(Named folder, std::string_view path, bool isFolder) const;
    bool IsAsset(std::string_view path) const;

private:
    enum class Kind { kLetter, kOneOf, kStar, kFolders, kAll };
    struct Part {
        Kind kind = Kind::kLetter;
        char letter = 0;
        std::bitset<256> letters = {};
    };
    struct Line {
        bool isForAssets = false, brings = false, isOnlyFolders = false;
        /// It is for the name alone, in whatever folder.
        bool isName = false;
        std::vector<Part> parts = {};
    };

    /// False when the line names nothing.
    static bool Read(std::string_view text, Line& line);
    static bool Fits(const std::vector<Part>& parts, std::string_view text);

    std::vector<Line> m_lines;
    bool m_isThere = false;
};

} // namespace next::team
