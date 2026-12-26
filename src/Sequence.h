#pragma once

namespace Sequence
{
    // True while the actor is in a killmove, execution or other paired animation,
    // or (player only) while a kill camera is running.
    bool Active(RE::Actor* a_actor);
}
