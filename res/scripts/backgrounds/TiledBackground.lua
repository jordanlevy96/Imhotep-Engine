-- TiledBackground.lua
--
-- Configures the procedural tiled background renderer (C++) for Tetris.
-- This is intentionally lightweight: heavy lifting lives in C++.

TiledBackground = {
    -- The editor calls ready() to show the ground, and again after each change to a setting below.
    editorPreview = true,

    -- The settings the editor offers, one line each (docs/architecture/API_CONTRACTS.md, Script settings).
    -- The terrain demo's panel (res/ui/state/terrain.lua) shows the mountain sliders too.
    controls = {
        { group = "Mountains", key = "terrain", label = "Terrain", hint = "The sliders you have moved stay as they are.",
          options = { { value = "folds", label = "Folds" }, { value = "peaks", label = "Peaks" } } },
        { group = "Mountains", key = "mountainHeight", label = "Mountain height", min = 0, max = 500, digits = 0,
          hint = "How tall the peaks are." },
        { group = "Mountains", key = "mountainFeatureSize", label = "Peak size", min = 30, max = 300, digits = 0,
          hint = "How wide each mountain is. Low gives many small ones, high gives a few broad ones." },
        { group = "Mountains", key = "mountainDetail", label = "Ruggedness", min = 0, max = 1, digits = 2,
          hint = "Low is smooth hills. High is sharp, jagged ridges." },
        { group = "Mountains", key = "mountainFadeDistance", label = "Climb", min = 5, max = 100, digits = 0,
          hint = "Low lifts the land right at the horizon. High makes it climb slowly toward the back." },
        { group = "Valley", key = "mountainSideOffsetX", label = "Valley width", min = 0, max = 200, digits = 0,
          hint = "How far apart the two ranges stand." },
        { group = "Valley", key = "mountainSideWidthX", label = "Valley sides", min = 1, max = 150, digits = 0,
          hint = "Low is a steep step up from the valley. High is a wide, gentle bowl." },
        { group = "Valley", key = "mountainSideBase", label = "Valley floor", min = 0, max = 1, digits = 2,
          hint = "Low is a flat valley. High fills it with mountains." },
        { group = "Lines", key = "mountainGridScale", label = "Line spacing", min = 1, max = 10, digits = 1,
          hint = "How far apart the lines on the mountains are. The land itself stays the same." },
        { group = "Lines", key = "gridSpacing", label = "Ground line spacing", min = 1, max = 16, digits = 1,
          hint = "How far apart the thin lines are, on the ground and the mountains." },
        { group = "Lines", key = "majorEvery", label = "Thick line every", min = 1, max = 12, digits = 0,
          hint = "Every how many lines one is thick." },
        { group = "Lines", key = "minorLineWidth", label = "Thin line width", min = 0, max = 0.5, digits = 2 },
        { group = "Lines", key = "majorLineWidth", label = "Thick line width", min = 0, max = 0.5, digits = 2 },
        { group = "Lines", key = "horizonLinePixels", label = "Horizon line", min = 0, max = 10, digits = 1,
          hint = "How thick the line at the horizon is." },
        { group = "Colors", key = "minorLineColor", label = "Thin lines", color = true,
          hint = "Also the lines on the mountains." },
        { group = "Colors", key = "majorLineColor", label = "Thick lines", color = true,
          hint = "Also the line at the horizon." },
        { group = "Shadows", key = "sunShadowStrength", label = "Ground shadows", min = 0, max = 1, digits = 2,
          hint = "How dark objects' shadows are on the ground. 0 is none. The scene needs a sun." }
    },

    -- YAML-configurable (strings supported by C++ Configure parser)
    enabled = true,
    planeY = 0.0,
    farDistance = 250.0,
    widthMultiplier = 1.2,

    -- GPU tile cache:
    -- - tileResolution affects only the *base gradient* (grid lines are procedural in the shader).
    -- - heightResolution controls the resolution of the elevation layer (R16) used to form mountains.
    -- - cacheSlots controls how many tiles can be resident at once (more = less churn).
    tileResolution = 256,
    heightResolution = 64,
    cacheSlots = 128,
    maxUploadsPerFrame = 8,

    -- LOD:
    -- - tileWorldSize is the coarsest tile size at lod=0 (world units per tile edge).
    -- - Each finer LOD subdivides by lodScale (tileSize_lod = tileWorldSize / lodScale^lod).
    -- - NOTE: current implementation is a quadtree, so lodScale must be 2.0.
    -- - lodSplitFactor controls when a tile is refined: if a tile's center is closer than
    --   (tileSize * lodSplitFactor) along the camera forward axis, it can split.
    tileWorldSize = 1024,
    lodCount = 16,
    lodScale = 2.0,
    lodSplitFactor = 6.0,

    -- Tile mesh:
    -- - meshResolution is the number of segments per tile edge (higher = smoother mountain silhouettes).
    -- - Vertex count per instance is ~ (meshResolution^2 * 2 triangles).
    meshResolution = 32,

    -- Grid (world units):
    -- - gridSpacing is distance between minor (thin) lines.
    -- - majorEvery makes every Nth minor line a major (thick) line.
    -- - minorLineWidth/majorLineWidth are HALF-widths (world units). Smaller = thinner/crisper.
    -- - Colors are RGB [0..1]. majorLineColor also colors the horizon line.
    gridSpacing = 4.0,
    majorEvery = 4,
    minorLineWidth = 0.08,
    majorLineWidth = 0.2,
    minorLineColor = { r = 0.0, g = 0.85, b = 1.0 },
    majorLineColor = { r = 1.0, g = 0.0, b = 0.8 },

    -- Horizon termination line:
    -- - Grid is rendered out to farDistance and ends on a line of the major color.
    -- - horizonLinePixels is the approximate thickness in pixels (AA included).
    horizonLinePixels = 2.0,

    -- Mountains (distant terrain beyond the horizon):
    -- - mountainExtraDistance extends rendering beyond farDistance so displaced terrain is visible.
    -- - mountainHeight controls peak amplitude (world units above planeY).
    -- - mountainFeatureSize is the easier way to think about noise frequency (world units):
    --     Bigger => broader, smoother ranges (fewer peaks across the horizon).
    --     Smaller => more peaks / "noisy" terrain.
    --   Internally: noiseScale ~= 1 / mountainFeatureSize.
    -- - mountainNoiseScale is a legacy/low-level override (world units -> noise space). If mountainFeatureSize > 0,
    --   mountainNoiseScale is ignored.
    -- - mountainDetail (0..1) controls ruggedness:
    --     0.0 : smooth rolling hills
    --     0.5 : ridged peaks with some smoothing (good default)
    --     1.0 : sharp ridges / crags (can look noisy if featureSize is too small)
    --   Higher values also increase ridge frequency so distant silhouettes read less like a smooth band.
    -- - mountainFadeDistance controls how quickly mountains rise after the horizon (world units).
    --   If you see a "wall" at the horizon, increase this; if mountains feel too flat, decrease it.
    -- - mountainRiseExponent shapes the rise curve after the horizon:
    --     < 1.0 => rises sooner (mountains "read" earlier near the horizon)
    --     > 1.0 => rises later (flatter band near the horizon)
    -- - skirtDepth is a small downward drop on coarse tile edges to hide LOD cracks in displaced regions.
    --   Keep this small (0.25 - 1.0) to avoid visible bands.
    -- - mountainGridScale multiplies gridSpacing for the mountain region only:
    --     1.0 => same grid density as the ground (often too dense / moiré)
    --     3.0-6.0 => fewer lines so the mountain silhouette reads better
    -- - mountainMajorStrength controls magenta major lines on mountains:
    --     0.0 => disable magenta majors on mountains (typical synthwave refs use blue wireframe)
    --     1.0 => same major lines everywhere
    -- Baseline tuning (good starting point):
    -- - Keep mountainExtraDistance reasonably large so you see an actual mountain surface, not just a thin horizon band.
    -- - Keep mountainFadeDistance <= mountainExtraDistance for a clean rise after the horizon.
    --
    -- Where the heights come from:
    -- - mountainSource: "folds" = long folds that run away from the camera; "peaks" = separate peaks and passes.
    -- - mountainOcclusion: near mountains hide the ones behind them. Off, far ones can show through.
    mountainSource = "folds",
    mountainOcclusion = false,
    mountainExtraDistance = 100.0,
    mountainHeight = 240.0,
    mountainFeatureSize = 100.0,
    mountainNoiseScale = 0.0, -- legacy override (ignored when mountainFeatureSize > 0)
    mountainDetail = 0.88,
    mountainFadeDistance = 45.0,
    mountainRiseExponent = 0.65,
    skirtDepth = 0.5,

    -- Shadows of the scene's objects on the ground: 0 = none, 1 = black. Needs a sun in the scene's environment.
    sunShadowStrength = 0.6,

    mountainGridScale = 4.0,
    mountainMajorStrength = 0.0,

    -- Mountain composition (optional):
    -- Bias the generated height tiles so there are two dominant ranges (left/right) with a flatter center valley.
    -- This mask is applied in the CPU tile generator (world-X), so it's deterministic and stable per tile key.
    -- - mountainSideOffsetX widens the valley / pushes mountains outward (half-width in world units around X=0).
    -- - mountainSideWidthX controls how soft the transition is at the valley boundary:
    --     small => flatter center band + then a ramp
    --     large => smooth bowl (less "trench-like")
    -- - mountainSideBase is the valley-center amplitude multiplier [0..1] (0=flat center, 0.1=some hills).
    mountainSideStrength = 1.0, -- 0 disables, 1 full effect
    mountainSideOffsetX = 60.0,
    mountainSideWidthX = 40.0,
    mountainSideBase = 0.02,

    -- Looks to choose from: terrain picks one of terrains, and its settings replace the ones above.
    -- "folds" is VaporQube's look and changes nothing. "mine" is there once the terrain sliders have saved one.
    terrain = "folds",
    terrains = {
        folds = {},
        peaks = {
            mountainSource = "peaks",
            mountainOcclusion = true,
            mountainHeight = 200.0,
            mountainFeatureSize = 110.0,
            mountainDetail = 0.4
        }
    },

    -- Every setting in use: this script's own, then the look that terrain names, then what the scene sets.
    settings = function(self)
        local settings = {
            enabled = self.enabled,
            planeY = self.planeY,
            farDistance = self.farDistance,
            widthMultiplier = self.widthMultiplier,
            tileResolution = self.tileResolution,
            heightResolution = self.heightResolution,
            cacheSlots = self.cacheSlots,
            maxUploadsPerFrame = self.maxUploadsPerFrame,
            tileWorldSize = self.tileWorldSize,
            lodCount = self.lodCount,
            lodScale = self.lodScale,
            lodSplitFactor = self.lodSplitFactor,

            meshResolution = self.meshResolution,

            gridSpacing = self.gridSpacing,
            majorEvery = self.majorEvery,
            minorLineWidth = self.minorLineWidth,
            majorLineWidth = self.majorLineWidth,
            minorLineColor = self.minorLineColor,
            majorLineColor = self.majorLineColor,

            horizonLinePixels = self.horizonLinePixels,

            mountainSource = self.mountainSource,
            mountainOcclusion = self.mountainOcclusion,
            mountainExtraDistance = self.mountainExtraDistance,
            mountainHeight = self.mountainHeight,
            mountainFeatureSize = self.mountainFeatureSize,
            mountainNoiseScale = self.mountainNoiseScale,
            mountainDetail = self.mountainDetail,
            mountainFadeDistance = self.mountainFadeDistance,
            mountainRiseExponent = self.mountainRiseExponent,
            skirtDepth = self.skirtDepth,
            sunShadowStrength = self.sunShadowStrength,
            mountainGridScale = self.mountainGridScale,
            mountainMajorStrength = self.mountainMajorStrength,

            mountainSideStrength = self.mountainSideStrength,
            mountainSideOffsetX = self.mountainSideOffsetX,
            mountainSideWidthX = self.mountainSideWidthX,
            mountainSideBase = self.mountainSideBase
        }
        local look = self.terrains[self.terrain]
        if not look then
            log_warning("[TiledBackground] No terrain named '" .. tostring(self.terrain) .. "'; using the settings as they are")
        end
        local fromScene = self.__sceneFields or {}
        for name, value in pairs(look or {}) do
            if not fromScene[name] then
                settings[name] = value
            end
        end
        return settings
    end,

    ready = function(self)
        if not BackgroundTiles then
            log_error("[TiledBackground] BackgroundTiles API not found")
            return
        end

        self.terrains.mine = self:loadMine()
        BackgroundTiles.Configure(self:settings())

        BackgroundTiles.Enable(self.enabled)
    end,

    -- Where the terrain sliders (res/ui/state/terrain.lua) save a look.
    minePath = function()
        local game = GameManager.conf.gamePath or ""
        return game ~= "" and game .. "/conf/TerrainMine.lua" or GameManager.conf.resPath .. "scripts/backgrounds/TerrainMine.lua"
    end,

    -- The saved look, or nil.
    loadMine = function(self)
        local file = io.open(self.minePath(), "r")
        if not file then
            return nil
        end
        file:close()
        local ok, look = pcall(dofile, self.minePath())
        if not ok or type(look) ~= "table" then
            log_error("[TiledBackground] Can't read " .. self.minePath() .. ": " .. tostring(look))
            return nil
        end
        return look
    end,

    -- Change the look while the game runs.
    setTerrain = function(self, name)
        self.terrain = name
        self:ready()
    end,

    process = function(self, _deltaMs)
        -- Future: hook time-based scrolling or palette changes here if desired.
    end
}
