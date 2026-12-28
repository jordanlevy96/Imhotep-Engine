-- Input for the terrain demo: Space switches between the terrains, Escape closes.
local input = { _contract = { role = "input", needs = { "ui" } } }

function input:handleInput()
    while #EventQueue > 0 do
        local event = table.remove(EventQueue, 1)
        if event.type == InputTypes.KEY then
            if event.input == "SPACE" then
                TiledBackground:setTerrain(TiledBackground.terrain == "peaks" and "folds" or "peaks")
                SetUIValue("data.terrain", TiledBackground.terrain)
                RefreshUI()
            elseif event.input == "ESCAPE" then
                GameManager.window:CloseWindow()
            end
        end
    end
end

return input
