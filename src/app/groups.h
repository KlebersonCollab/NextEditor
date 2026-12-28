#pragma once
#include <string>
#include <vector>

namespace next {

/// Where a new group goes, beside the one that it comes from.
enum class Side { Left, Right, Up, Down };

/// The groups of tabs of a window, as in VS Code: a tree whose leaves are the groups, and whose branches lay their children side by
/// side or one under the other.
struct GroupNode {
    bool operator==(const GroupNode&) const = default;
    bool IsGroup() const { return children.empty(); }

    /// Number of the group, for a leaf. The tabs say in which group they are with it.
    int group = 1;
    /// Name of the tab in front, for a leaf.
    std::string active;
    /// The children are side by side, or one under the other.
    bool isRow = true;
    std::vector<GroupNode> children;
    /// Part of the room of each child. They add up to 1.
    std::vector<float> shares;
};

GroupNode* FindGroup(GroupNode& root, int group);
const GroupNode* FindGroup(const GroupNode& root, int group);
/// Numbers of the groups, from the left and from the top.
std::vector<int> GroupsOf(const GroupNode& root);
/// Puts the new group `added` beside `group`, with half of its room. False when `group` is not in the tree.
bool SplitGroup(GroupNode& root, int group, int added, Side side);
/// Puts the new group `added` at the right of `beside`, with this part of the whole width. The groups in the same row give the room,
/// each one its part. False when `beside` is not in the tree.
bool AddGroupAtRight(GroupNode& root, int beside, int added, float width);
/// Puts a group that was taken out back where it was in the tree `before`, with the size that it had. False when none of the groups
/// that it was beside is left.
bool PutGroupBack(GroupNode& root, const GroupNode& before, int group);
/// The part of the whole width that a group has. 0 for one that is not in the tree.
float WidthOf(const GroupNode& root, int group);
/// Takes a group out, and its room goes to the one beside it. False for the last group, which stays.
bool RemoveGroup(GroupNode& root, int group);
/// Repairs a tree read from a file: no branch with one child, and shares that add up to 1.
void SettleTree(GroupNode& root);

} // namespace next
