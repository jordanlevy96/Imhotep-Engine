/** @file LiveSettings.h The values of an object in the game that plays, as controls in the editor. */
#pragma once

#include "editor/SettingControl.h"
#include "systems/LiveValues.h"

#include <map>
#include <string>
#include <vector>

/**
 * Turns what the game says about an object into the same controls that the object has while nothing plays.
 *
 * First come the settings that its script offers, as it offers them, then where the object is, then the script's other
 * fields. Their keys are those of LiveValues.
 */
namespace LiveSettings
{
    /**
     * @param offered The `controls` of the object's script
     * @param changed The values that were changed while playing, which can be put back
     */
    std::vector<EditorSetting> Get(const LiveValues::List &values, const std::vector<SettingControl> &offered,
                                   const std::map<std::string, std::string> &changed);
}
