#pragma once
// Reach Visualization by C2G. Visual-only range circle. No game memory writes, no reach or hit changes.

#include <vector>

namespace reach_vis {
// Another player's feet position minus yours, in world blocks.
// Leave out invisible players and ones hidden behind walls.
struct Target { float dx, dy, dz; };

bool enable(const char* modId);   // call from your mod's enable()
void disable();                   // call from your mod's disable()
// Call once per frame while in a world, in first person.
// pitchDeg: positive = looking down. vfovDeg: vertical FOV.
void onFrame(int width, int height, float pitchDeg, float vfovDeg,
             float yawDeg, const std::vector<Target>& players);
void clear();                     // call when leaving the world / third person
}
