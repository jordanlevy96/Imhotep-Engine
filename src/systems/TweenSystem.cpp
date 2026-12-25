#include "systems/TweenSystem.h"

static Registry *registry = &Registry::GetInstance();

namespace
{
    /// Run the callback from a copy: it may add tweens, which moves the array its own captures live in.
    void RunCallback(EntityID id, const Tween &tween, const glm::vec3 &value)
    {
        const auto callback = tween.Func;
        callback(id, value);
    }
}

void TweenSystem::Update(float delta)
{
    registry->ForEach<Tween>([delta](EntityID id, Tween &tween)
    {
        if (tween.isActive)
        {
            UpdateTween(id, tween, delta);
        }
    });
}

void TweenSystem::UpdateTween(EntityID id, Tween &tween, float delta)
{
    tween.elapsed += delta;

    if (tween.elapsed >= tween.Duration)
    {
        RunCallback(id, tween, tween.End);
        // The callback may add tweens (growing the array), so re-fetch by ID.
        // The component is still stored even if the callback destroyed the
        // entity: removal waits until the ForEach loop ends.
        registry->GetComponentSet<Tween>().GetComponent(id).isActive = false;
        return;
    }

    switch (tween.Type)
    {
    case (TransitionType::TRANS_LINEAR):
    {
        glm::vec3 newVal = tween.Start + (tween.End - tween.Start) * (tween.elapsed / tween.Duration);

        glm::vec3 lowerBound = glm::min(tween.Start, tween.End);
        glm::vec3 upperBound = glm::max(tween.Start, tween.End);
        glm::vec3 value = glm::clamp(newVal, lowerBound, upperBound);
        RunCallback(id, tween, value);
        break;
    }
    case (TransitionType::TRANS_SINE):
    {
        glm::vec3 newVal = tween.Start + (tween.End - tween.Start) * (float)sin((tween.elapsed / tween.Duration) * (3.1415926535897 / 2));

        glm::vec3 lowerBound = glm::min(tween.Start, tween.End);
        glm::vec3 upperBound = glm::max(tween.Start, tween.End);
        glm::vec3 value = glm::clamp(newVal, lowerBound, upperBound);
        RunCallback(id, tween, value);
        break;
    }
    }
}
