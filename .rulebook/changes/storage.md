---
type: added
---
- **A place for temporary files and caches:** two settings under Storage name the folders, such as `L:/NextCache` for temporary files and `W:/NextCache` for the caches of builds. Each project gets a folder of its own inside, and what is downloaded by Zig, pip and npm is there once for all projects. It counts for terminals, agents and commands that start from then on. Without the settings, or when the disk is missing, all stays as before. It costs no tokens.
