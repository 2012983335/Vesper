#pragma once
namespace scenehealth {
// Captured wallpapers depend on a signed-in user's browser and Wallpaper Engine.
// A new lock retries those dependencies. Native renderer failures retain their limit.
inline int FailuresForLock(int previous, bool captured) { return captured ? 0 : previous; }
}
