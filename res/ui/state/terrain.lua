-- Terrain sliders: drag a slider and TiledBackground's mountains change with it. Used by res/conf/terrain_demo.yaml.
-- Nothing is kept until save, which writes the look "mine" (TiledBackground:minePath()).

-- The mountain sliders in TiledBackground.lua's controls list. To add one, add a line there.
local function sliders()
    local mountains = {}
    for _, control in ipairs(TiledBackground.controls) do
        if control.min and control.key:find("^mountain") then
            table.insert(mountains, control)
        end
    end
    return mountains
end

local LOOKS = {
    { name = "folds", label = "Folds (VaporQube today)" },
    { name = "peaks", label = "Peaks" },
    { name = "mine", label = "Mine" },
}

-- What a saved look holds besides the sliders.
local ALSO_SAVED = { "mountainSource", "mountainOcclusion" }

local panel = { data = { sliders = {}, looks = LOOKS, look = "", note = "", fps = 0 }, methods = {} }
local settings = {}    -- What the ground is drawn with now
local grabbed = nil    -- Key of the slider under the mouse button
local changed = false  -- settings have not reached the ground yet

local function show()
    panel.data.sliders = {}
    for _, slider in ipairs(sliders()) do
        local value = tonumber(settings[slider.key])
        local across = math.max(0, math.min(1, (value - slider.min) / (slider.max - slider.min)))
        table.insert(panel.data.sliders, {
            key = slider.key,
            label = slider.label,
            hint = slider.hint,
            percent = string.format("%.1f", across * 100),
            value = string.format("%." .. slider.digits .. "f", value),
        })
    end
end

-- Start again from one of TiledBackground's looks.
function panel.methods.pick(_self, name)
    if not TiledBackground.terrains[name] then
        panel.data.note = "Nothing saved yet."
        return
    end
    TiledBackground.terrain = name
    settings = TiledBackground:settings()
    changed = true
    panel.data.note = ""
    show()
    SetUIValue("data.look", name) -- Also redraws the panel when no click asked for this
end

function panel.methods.grab(self, key, event)
    grabbed = key
    self.methods.drag(self, event)
end

function panel.methods.drag(_self, event)
    if not grabbed then
        return
    end
    for _, slider in ipairs(sliders()) do
        if slider.key == grabbed then
            local value = slider.min + math.max(0, math.min(1, event.across)) * (slider.max - slider.min)
            settings[slider.key] = tonumber(string.format("%." .. slider.digits .. "f", value))
        end
    end
    changed = true
    panel.data.look = ""
    panel.data.note = ""
    show()
end

function panel.methods.release()
    grabbed = nil
end

function panel.methods.save()
    local names = {}
    for _, name in ipairs(ALSO_SAVED) do
        table.insert(names, name)
    end
    for _, slider in ipairs(sliders()) do
        table.insert(names, slider.key)
    end

    local file, problem = io.open(TiledBackground.minePath(), "w")
    if not file then
        panel.data.note = "Not saved: " .. problem
        return
    end
    local mine = {}
    file:write("-- Saved by the terrain sliders (res/conf/terrain_demo.yaml). A scene uses it with terrain: \"mine\".\nreturn {\n")
    for _, name in ipairs(names) do
        mine[name] = settings[name]
        file:write("    ", name, " = ", string.format(type(mine[name]) == "string" and "%q" or "%s", tostring(mine[name])), ",\n")
    end
    file:write("}\n")
    file:close()

    TiledBackground.terrains.mine = mine
    TiledBackground.terrain = "mine"
    panel.data.look = "mine"
    panel.data.note = "Saved as Mine. VaporQube keeps its look."
    show()
end

-- Once per frame, however many times the mouse moved: hand the settings to the ground.
function panel.apply()
    if changed then
        BackgroundTiles.Configure(settings)
        changed = false
    end
end

-- This file runs before the scene is loaded. Once the ground is there, the scene shows its look with
-- TerrainPanel.methods.pick (res/scripts/tests/TerrainDemo.lua).
TerrainPanel = panel
return panel
