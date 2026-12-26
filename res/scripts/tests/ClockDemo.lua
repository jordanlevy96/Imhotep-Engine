-- Pause and game speed: moves its own cube each tick, keeps TweenCube moving with a tween, and shows game
-- time. The scene can set speed (a SimulationSpeed name) and pauseAtTick.
ClockDemo = { ticks = 0, tweens = 0 }

local HALF_WIDTH = 6
local CROSSING_MS = 2000

function ClockDemo:ready()
    GameManager.camera:SetPerspective(45)
    GameManager.camera.transform.Pos = vec3(0, 0, 20)
    self.tweenCube = GetEntityByName("TweenCube")
    CreateTweenComponent(self.tweenCube, CROSSING_MS)
    self:startTween()
    if self.speed then
        GameManager:SetSimulationSpeed(SimulationSpeed[self.speed])
    end
end

function ClockDemo:startTween()
    local tween = GetTween(self.tweenCube)
    local side = self.tweens % 2 == 0 and -HALF_WIDTH or HALF_WIDTH
    local y = GetTransform(self.tweenCube).Pos.y
    tween.Start = vec3(side, y, 0)
    tween.End = vec3(-side, y, 0)
    tween.Duration = CROSSING_MS
    tween.elapsed = 0
    tween.isActive = true
    self.tweens = self.tweens + 1
end

function ClockDemo:process(deltaMs)
    self.ticks = self.ticks + 1
    self.gameMs = (self.gameMs or 0) + deltaMs

    -- Back and forth, one crossing every CROSSING_MS of game time.
    local crossing = self.gameMs / CROSSING_MS
    local part = crossing % 1
    if math.floor(crossing) % 2 == 1 then
        part = 1 - part
    end
    GetTransform(self.__entityId).Pos.x = -HALF_WIDTH + 2 * HALF_WIDTH * part

    if not GetTween(self.tweenCube).isActive then
        log_info("tween " .. self.tweens .. " done at tick " .. self.ticks)
        self:startTween()
    end
    if self.pauseAtTick and self.ticks == tonumber(self.pauseAtTick) then
        GameManager:Pause()
    end
end

return ClockDemo
