-- Puts the camera where VaporQube has it, so the terrain looks as it does in the game, and fills the sliders.
TerrainDemo = {}

function TerrainDemo:ready()
    GameManager.camera:SetPerspective(45)
    GameManager.camera.transform.Pos = vec3(9, 19, 54)
    TerrainPanel.methods.pick(TerrainPanel, TiledBackground.terrain)
end

function TerrainDemo:process(_deltaMs)
end

return TerrainDemo
