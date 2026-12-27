-- Turns the shapes of the graphics demo scene around a tilted axis, a full turn every 360 / degreesPerTick ticks.
GraphicsDemo = {}

local SHAPES = { "Cube", "Slab", "Octahedron", "OutlinedCube" }

function GraphicsDemo:ready()
    GameManager.camera:SetPerspective(45)
    GameManager.camera.transform.Pos = vec3(0, 5, 14)
    GameManager.camera:SetYawPitch(90, -21)

    -- A plain gradient behind the shapes, so edges show against something.
    BackgroundSky.Configure({
        topColor = { r = 0.16, g = 0.19, b = 0.25 },
        bottomColor = { r = 0.36, g = 0.40, b = 0.46 },
        horizonGlow = 0.0,
        sunRadius = 0.0,
        sunGlow = 0.0,
        mountainsEnabled = false
    })
    BackgroundSky.Enable(true)
end

function GraphicsDemo:process(_deltaMs)
    for _, name in ipairs(SHAPES) do
        RotateEntity(GetEntityByName(name), tonumber(self.degreesPerTick), vec3(0.25, 1, 0))
    end
end

return GraphicsDemo
