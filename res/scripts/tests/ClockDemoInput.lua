-- Input for the clock demo. handleInput runs every frame, also while the game is paused.
local input = { _contract = { role = "input", needs = { "ui" } } }

local SPEED_KEYS = {
    ["1"] = SimulationSpeed.NORMAL,
    ["2"] = SimulationSpeed.FAST,
    ["3"] = SimulationSpeed.FASTEST,
}

function input:handleInput()
    while #EventQueue > 0 do
        local event = table.remove(EventQueue, 1)
        if event.type == InputTypes.KEY then
            if event.input == "P" then
                GameManager:TogglePause()
            elseif event.input == "ESCAPE" then
                GameManager.window:CloseWindow()
            elseif SPEED_KEYS[event.input] then
                GameManager:SetSimulationSpeed(SPEED_KEYS[event.input])
            end
        elseif event.type == InputTypes.CURSOR then
            GameManager.htmlRenderer:UpdateHoverState(event.input.x, event.input.y)
        elseif event.type == InputTypes.CLICK then
            GameManager.htmlRenderer:HandleClickEvent(event.input.x, event.input.y, event.input.z)
        end
    end
    self:showClock()
end

function input:showClock()
    local now = os.time()
    if not self.startedAt then
        -- os.time() has no fractions, so start both counts as a second begins.
        self.firstSecond = self.firstSecond or now
        if now == self.firstSecond then
            return
        end
        self.startedAt, self.startTicks = now, ClockDemo.ticks
    end

    local speed = GameManager:IsPaused() and "Paused"
        or string.format("Speed %gx", GameManager:GetSimulationMultiplier())
    SetUIValue("data.speed", speed)
    SetUIValue("data.gameTime", string.format("%.1f s", (ClockDemo.ticks - self.startTicks) / 60))
    SetUIValue("data.realTime", string.format("%d s", now - self.startedAt))
    RefreshUI()
end

return input
