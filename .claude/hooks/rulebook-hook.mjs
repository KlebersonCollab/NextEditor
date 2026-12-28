// Cross-platform launcher for @hivehub/rulebook's hook-main.js.
// Avoids machine-specific paths in .claude/settings.json by resolving via:
//   1. RULEBOOK_HOOK_MAIN env var
//   2. local node_modules
//   3. `npm root -g` (works across nvm, nvm4w, fnm, volta, Homebrew, Windows npm)
//   4. common env-based global node_modules locations
// Fail-open: always exits 0 if rulebook is not installed or fails.

import { execFileSync } from "node:child_process";
import { existsSync } from "node:fs";
import { createRequire } from "node:module";
import path from "node:path";
import { pathToFileURL } from "node:url";

const RELATIVE_ENTRY = path.join("@hivehub", "rulebook", "dist", "cli", "hook-main.js");

function findHookMain() {
  const envPath = process.env.RULEBOOK_HOOK_MAIN;
  if (envPath && existsSync(envPath)) return envPath;

  const projectDir = process.env.CLAUDE_PROJECT_DIR || process.cwd();
  const localCandidate = path.join(projectDir, "node_modules", RELATIVE_ENTRY);
  if (existsSync(localCandidate)) return localCandidate;

  try {
    const req = createRequire(import.meta.url);
    const resolved = req.resolve("@hivehub/rulebook/dist/cli/hook-main.js");
    if (existsSync(resolved)) return resolved;
  } catch {
    // not installed locally
  }

  try {
    const npmBin = process.platform === "win32" ? "npm.cmd" : "npm";
    const globalRoot = execFileSync(npmBin, ["root", "-g"], {
      encoding: "utf8",
      stdio: ["ignore", "pipe", "ignore"],
      timeout: 4000,
    }).trim();
    if (globalRoot) {
      const candidate = path.join(globalRoot, RELATIVE_ENTRY);
      if (existsSync(candidate)) return candidate;
    }
  } catch {
    // npm unavailable
  }

  const envRoots = [
    process.env.APPDATA && path.join(process.env.APPDATA, "npm", "node_modules"),
    process.env.NVM_SYMLINK && path.join(process.env.NVM_SYMLINK, "node_modules"),
    process.env.HOME && path.join(process.env.HOME, ".npm-global", "lib", "node_modules"),
  ].filter(Boolean);

  for (const root of envRoots) {
    const candidate = path.join(root, RELATIVE_ENTRY);
    if (existsSync(candidate)) return candidate;
  }

  return null;
}

const target = findHookMain();
if (target) {
  try {
    await import(pathToFileURL(target).href);
  } catch {
    // fail-open
  }
}
process.exitCode = 0;
