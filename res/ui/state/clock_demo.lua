return {
    data = { speed = "Speed 1x", gameTime = "0.0 s", realTime = "0 s" },
    methods = {
        togglePause = function() GameManager:TogglePause() end,
        normal = function() GameManager:SetSimulationSpeed(SimulationSpeed.NORMAL) end,
        fast = function() GameManager:SetSimulationSpeed(SimulationSpeed.FAST) end,
        fastest = function() GameManager:SetSimulationSpeed(SimulationSpeed.FASTEST) end,
    }
}
