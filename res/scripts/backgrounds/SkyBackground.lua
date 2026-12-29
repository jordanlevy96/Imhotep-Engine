-- SkyBackground.lua
--
-- Configures the fullscreen sky background renderer (C++).
-- This is intentionally lightweight: heavy lifting lives in C++/GLSL.

SkyBackground = {
    -- The editor calls ready() to show the sky, and again after each change to a setting below.
    editorPreview = true,

    -- The settings the editor offers, one line each (docs/architecture/API_CONTRACTS.md, Script settings).
    controls = {
        { group = "Sun", key = "sunPos.y", label = "Sun height", min = 0, max = 1, hint = "0 is the bottom of the screen, 1 the top." },
        { group = "Sun", key = "sunPos.x", label = "Sun left to right", min = 0, max = 1 },
        { group = "Sun", key = "sunRadius", label = "Sun size", min = 0, max = 0.5 },
        { group = "Sun", key = "sunGlow", label = "Glow around the sun", min = 0, max = 1 },
        { group = "Stripes", key = "sunStripeCount", label = "Stripes", min = 0, max = 30, digits = 0,
          hint = "How many dark stripes cross the sun. 0 is none." },
        { group = "Stripes", key = "sunStripeFill", label = "Stripe gaps", min = 0, max = 1,
          hint = "Low makes the dark stripes thick. High makes them thin." },
        { group = "Stripes", key = "sunStripeTopClear", label = "Clear top", min = 0, max = 1,
          hint = "How much of the sun, from its top, has no stripes." },
        { group = "Stripes", key = "sunHorizonMix", label = "Horizon color in the sun", min = 0, max = 1,
          hint = "How much the bottom of the sun takes on the horizon's color." },
        { group = "Sky", key = "horizonY", label = "Horizon height", min = 0, max = 1,
          hint = "Where the horizon glow sits. Without glow it changes nothing." },
        { group = "Sky", key = "horizonGlow", label = "Horizon glow", min = 0, max = 0.5,
          hint = "How far the horizon's color spreads." },
        { group = "Colors", key = "topColor", label = "Top of the sky", color = true },
        { group = "Colors", key = "horizonColor", label = "Horizon", color = true },
        { group = "Colors", key = "bottomColor", label = "Bottom of the sky", color = true },
        { group = "Colors", key = "sunColor", label = "Sun", color = true }
    },

    enabled = true,

    -- Colors are in linear RGB [0..1].
    topColor = { r = 0.12, g = 0.65, b = 0.90 },
    bottomColor = { r = 0.02, g = 0.02, b = 0.08 },

    -- Horizon:
    -- horizonY is vertical position [0..1] (0=bottom, 1=top).
    -- horizonGlow controls the blend half-width.
    horizonY = 0.40,
    horizonGlow = 0.0,
    horizonColor = { r = 0.95, g = 0.10, b = 0.80 },

    -- Sun:
    -- sunPos is UV [0..1] with (0,0) at bottom-left.
    -- sunRadius is UV-space radius; sunGlow expands the halo radius relative to sunRadius.
    -- sunStripeCount enables horizontal stripes (0 disables).
    -- sunStripeFill is the lit fraction of each stripe period [0..1] (lower = thicker gaps).
    -- sunStripeTopClear keeps the top portion of the disc solid [0..1] (classic synthwave look).
    -- sunHorizonMix mixes the bottom of the sun toward horizonColor [0..1] (adds pink near the horizon).
    sunPos = { x = 0.5, y = 0.6 },
    sunRadius = 0.12,
    sunGlow = 0.14,
    sunColor = { r = 1.00, g = 0.55, b = 0.15 },
    sunStripeCount = 10,
    sunStripeFill = 0.65,
    sunStripeTopClear = 0.5,
    sunHorizonMix = 0.55,

    -- Mountains (distant silhouette)
    -- NOTE: For the synthwave background, we prefer the tiled terrain mountains (with grid lines),
    -- so the sky silhouette mountains are disabled by default.
    mountainsEnabled = false,
    mountainsOccludeSun = true,
    mountainColor = { r = 0.08, g = 0.02, b = 0.12 },
    mountainBaseY = 0.36,
    mountainHeight = 0.10,
    mountainScale = 2.2,
    mountainDetail = 0.55,
    mountainScrollSpeed = 0.0,
    mountainEdgePixels = 1.5,

    ready = function(self)
        if not BackgroundSky then
            log_error("[SkyBackground] BackgroundSky API not found")
            return
        end

        BackgroundSky.Configure({
            enabled = self.enabled,
            topColor = self.topColor,
            bottomColor = self.bottomColor,
            horizonY = self.horizonY,
            horizonGlow = self.horizonGlow,
            horizonColor = self.horizonColor,
            sunPos = self.sunPos,
            sunRadius = self.sunRadius,
            sunGlow = self.sunGlow,
            sunColor = self.sunColor,
            sunStripeCount = self.sunStripeCount,
            sunStripeFill = self.sunStripeFill,
            sunStripeTopClear = self.sunStripeTopClear,
            sunHorizonMix = self.sunHorizonMix,

            mountainsEnabled = self.mountainsEnabled,
            mountainsOccludeSun = self.mountainsOccludeSun,
            mountainColor = self.mountainColor,
            mountainBaseY = self.mountainBaseY,
            mountainHeight = self.mountainHeight,
            mountainScale = self.mountainScale,
            mountainDetail = self.mountainDetail,
            mountainScrollSpeed = self.mountainScrollSpeed,
            mountainEdgePixels = self.mountainEdgePixels
        })

        BackgroundSky.Enable(self.enabled)

        -- Tells the scene's light where this sun is. It counts in scenes that say `sun: { followSky: true }`.
        if self.enabled and self.sunRadius > 0 then
            SkySun.SetOnScreen(self.sunPos.x, self.sunPos.y)
        else
            SkySun.Clear()
        end
    end,

    process = function(self, _deltaMs)
        -- Reserved for future animation hooks.
    end
}
