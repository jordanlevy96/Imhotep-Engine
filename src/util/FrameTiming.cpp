/**
 * @file FrameTiming.cpp
 * @brief Implementation of unified frame timing abstraction
 */

#include "util/FrameTiming.h"
#include "util/Logger.h"
#include <algorithm>

FrameTiming::FrameTiming(FrameTimingMode mode, double targetFPS, double renderFPS)
	: m_mode(mode), m_targetFPS(targetFPS)
{
	m_fixedDelta = 1000.0 / targetFPS;
	m_renderDelta = (renderFPS > 0.0) ? (1000.0 / renderFPS) : m_fixedDelta;

	m_prevTime = Clock::now();
	m_frameStart = m_prevTime;

	LOG_DEBUG("FrameTiming initialized: mode={}, targetFPS={}, fixedDelta={}ms",
		(mode == FrameTimingMode::FIXED ? "FIXED" : (mode == FrameTimingMode::VARIABLE ? "VARIABLE" : "SIMPLE")),
		targetFPS, m_fixedDelta);
}

double FrameTiming::GameDelta(double realMs, double multiplier)
{
	return std::min(realMs * multiplier, MaxGameDelta);
}

void FrameTiming::Update()
{
	const auto now = Clock::now();
	const double realMs = std::chrono::duration<double, std::milli>(now - m_prevTime).count();
	m_prevTime = now;
	m_frameStart = now;
	Advance(realMs);
}

void FrameTiming::Advance(double realMs)
{
	m_delta = realMs;
	m_gameDelta = GameDelta(realMs, m_simMultiplier);

	if (m_mode != FrameTimingMode::SIMPLE)
	{
		m_accumulator += m_gameDelta;
	}
	if (m_mode == FrameTimingMode::VARIABLE)
	{
		m_renderAccumulator += m_delta;
	}
}

bool FrameTiming::ShouldUpdateFixedStep()
{
	return m_mode == FrameTimingMode::FIXED && ConsumeTick();
}

bool FrameTiming::ShouldUpdateSimulation()
{
	return m_mode == FrameTimingMode::VARIABLE && ConsumeTick();
}

bool FrameTiming::ConsumeTick()
{
	if (m_accumulator < m_fixedDelta)
	{
		return false;
	}
	m_accumulator -= m_fixedDelta;
	return true;
}

bool FrameTiming::ShouldRenderFrame()
{
	if (m_mode != FrameTimingMode::VARIABLE)
	{
		return true; // Always render in FIXED and SIMPLE modes
	}

	if (m_renderAccumulator >= m_renderDelta)
	{
		m_renderAccumulator -= m_renderDelta;
		return true;
	}

	return false;
}

double FrameTiming::GetElapsedMS() const
{
	auto now = Clock::now();
	return std::chrono::duration<double, std::milli>(now - m_prevTime).count();
}

double FrameTiming::GetFrameElapsedMS() const
{
	auto now = Clock::now();
	return std::chrono::duration<double, std::milli>(now - m_frameStart).count();
}

void FrameTiming::Reset()
{
	m_accumulator = 0.0;
	m_renderAccumulator = 0.0;
	m_delta = 0.0;
	m_gameDelta = 0.0;
	m_simMultiplier = 1.0f;
	m_prevTime = Clock::now();
	m_frameStart = m_prevTime;
}
