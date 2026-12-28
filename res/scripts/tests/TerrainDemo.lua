-- Puts the camera where VaporQube has it, so the terrain looks as it does in the game.
TerrainDemo = {}

function TerrainDemo:ready()
    GameManager.camera:SetPerspective(45)
    GameManager.camera.transform.Pos = vec3(9, 19, 54)
end

function TerrainDemo:process(_deltaMs)
end

return TerrainDemo
