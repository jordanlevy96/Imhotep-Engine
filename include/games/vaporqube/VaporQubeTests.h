/**
 * @file VaporQubeTests.h
 * @brief VaporQube-specific integration tests driven through the generic Game frame API
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

class Game;

namespace VaporQube
{
/**
 * @brief Run click event integration test
 * @param game Initialized Game instance
 * @return true if all assertions pass
 *
 * Waits for the UI to render, queries the "START GAME" button bounds,
 * simulates a click, and verifies the Lua UI state changed.
 */
bool RunClickTest(Game &game);

/**
 * @brief Run the deterministic start/move/rotate/drop scenario
 * @param game Initialized Game instance (test mode, live window)
 *
 * captureDirectory must exist when writing captures. Image ticks (1–5, at most four unique)
 * and video capture (1–300 frames) are mutually exclusive.
 */
bool RunScenarioTest(Game &game, std::uint32_t seed, const std::string &captureDirectory = {},
                     const std::vector<int> &captureTicks = {}, int captureVideoFrames = 0);
} // namespace VaporQube
