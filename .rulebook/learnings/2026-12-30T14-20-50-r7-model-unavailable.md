# Model is unavailable on first execution

**Source**: manual
**Date**: 2026-12-30
**Technique**: native-editor
**Check**: Any test that uses a model (e.g., automation, generate_image, generate_video, classify)

The first run of a model call failed with "Upstream request failed: Model is unavailable" error, even though the models appeared to be available and selectable in the UI. This suggests the model initialization or connection failed on the first attempt but succeeded on subsequent attempts.

The root cause appears to be a race condition or initialization timing issue where the model connection establishment failed on the first attempt but succeeded on retry. This is likely related to the model connection setup process in the codebase, possibly in the model loading or connection management logic.

Fix: Ensure proper model connection initialization and retry logic to handle transient connection failures during first-time model loading.