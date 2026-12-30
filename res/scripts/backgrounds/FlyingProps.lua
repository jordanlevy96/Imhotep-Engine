-- FlyingProps.lua (Tetris)
--
-- Small background effect: spawn simple props that drift along camera.front.
-- Heavy math helpers live in C++ (ComputeCameraSpawnPosition, MoveEntityAlongCameraFront, DistanceAlongCameraFront).

local function Trim(s)
    if type(s) ~= "string" then
        return s
    end
    return (s:gsub("^%s+", ""):gsub("%s+$", ""))
end

local function SplitCSV(s)
    local out = {}
    if type(s) ~= "string" then
        return out
    end

    for token in string.gmatch(s, "([^,]+)") do
        local v = Trim(token)
        if v ~= "" then
            table.insert(out, v)
        end
    end

    return out
end

local function ToNumber(v, default)
    if type(v) == "number" then
        return v
    end
    if type(v) == "string" then
        local n = tonumber(v)
        if n ~= nil then
            return n
        end
    end
    return default
end

local function ToBool(v, default)
    if type(v) == "boolean" then
        return v
    end
    if type(v) == "string" then
        local s = string.lower(Trim(v))
        if s == "true" or s == "1" or s == "yes" then
            return true
        end
        if s == "false" or s == "0" or s == "no" then
            return false
        end
    end
    return default
end

local function RandRange(minVal, maxVal)
    local a = minVal
    local b = maxVal
    if b < a then
        a = maxVal
        b = minVal
    end
    return a + (b - a) * math.random()
end

FlyingProps = {
    -- The settings the editor offers, one line each (docs/architecture/API_CONTRACTS.md, Script settings).
    controls = {
        { group = "Shapes", key = "models", label = "Shapes", files = "models/*.obj",
          hint = "Files in res/models, with commas between them." },
        { group = "Shapes", key = "maxProps", label = "Most at once", min = 0, max = 100, digits = 0 },
        { group = "Shapes", key = "spawnRate", label = "New per second", min = 0, max = 5 },
        { group = "Shapes", key = "scaleMin", label = "Smallest size", min = 0.1, max = 10, digits = 1 },
        { group = "Shapes", key = "scaleMax", label = "Largest size", min = 0.1, max = 10, digits = 1 },
        { group = "Flight", key = "speed", label = "Speed", min = 0, max = 60, digits = 1 },
        { group = "Flight", key = "travelSign", label = "Direction",
          options = { { value = 1, label = "Away" }, { value = -1, label = "Toward you" } } },
        { group = "Flight", key = "bobAmplitudeMin", label = "Least bobbing", min = 0, max = 20, digits = 1 },
        { group = "Flight", key = "bobAmplitudeMax", label = "Most bobbing", min = 0, max = 20, digits = 1 },
        { group = "Flight", key = "bobSpeedMin", label = "Slowest bobbing", min = 0, max = 10, digits = 1 },
        { group = "Flight", key = "bobSpeedMax", label = "Fastest bobbing", min = 0, max = 10, digits = 1 },
        { group = "Where", key = "spawnDistanceMin", label = "Nearest start", min = 0, max = 500, digits = 0 },
        { group = "Where", key = "spawnDistanceMax", label = "Farthest start", min = 0, max = 500, digits = 0 },
        { group = "Where", key = "despawnDistance", label = "Gone after", min = 50, max = 1500, digits = 0,
          hint = "How far away a shape disappears." },
        { group = "Where", key = "lateralRange", label = "Spread sideways", min = 0, max = 300, digits = 0 },
        { group = "Where", key = "verticalRange", label = "Spread up and down", min = 0, max = 200, digits = 0 },
        { group = "Where", key = "baseYOffset", label = "Height", min = -100, max = 100, digits = 0,
          hint = "Moves the whole swarm up or down." }
    },

    -- What the editor's scene view shows: the shapes as they are 45 seconds into the game, standing still.
    editorPreview = function(self)
        self:ready()
        for _ = 1, 45 do
            self:process(1000)
        end
    end,

    enabled = true,

    shader = "Basic.shader",
    models = "pyramid.obj,octahedron.obj,tetrahedron.obj,cube.obj",

    spawnRate = 0.75,         -- props/second
    maxProps = 24,            -- active props cap
    speed = 12.0,             -- units/second along camera.front
    travelSign = 1.0,         -- 1 = along camera.front, -1 = toward camera

    spawnDistanceMin = 80.0,  -- distance along camera.front from camera
    spawnDistanceMax = 140.0,
    despawnDistance = 700.0,  -- distance along camera.front before despawn

    lateralRange = 80.0,
    verticalRange = 40.0,
    baseYOffset = -10.0,

    scaleMin = 0.6,
    scaleMax = 2.5,

    bobAmplitudeMin = 0.0,
    bobAmplitudeMax = 3.0,
    bobSpeedMin = 0.5,
    bobSpeedMax = 1.5,

    _modelList = {},
    _renderComponents = {},
    _activeProps = {},
    _spawnAccumulatorMs = 0.0,
    _timeMs = 0.0,

    ready = function(self)
        self.enabled = ToBool(self.enabled, true)
        self.spawnRate = ToNumber(self.spawnRate, 0.75)
        self.maxProps = math.floor(ToNumber(self.maxProps, 24))
        self.speed = ToNumber(self.speed, 12.0)
        self.travelSign = ToNumber(self.travelSign, 1.0)

        self.spawnDistanceMin = ToNumber(self.spawnDistanceMin, 80.0)
        self.spawnDistanceMax = ToNumber(self.spawnDistanceMax, 140.0)
        self.despawnDistance = ToNumber(self.despawnDistance, 700.0)

        self.lateralRange = ToNumber(self.lateralRange, 80.0)
        self.verticalRange = ToNumber(self.verticalRange, 40.0)
        self.baseYOffset = ToNumber(self.baseYOffset, -10.0)

        self.scaleMin = ToNumber(self.scaleMin, 0.6)
        self.scaleMax = ToNumber(self.scaleMax, 2.5)

        self.bobAmplitudeMin = ToNumber(self.bobAmplitudeMin, 0.0)
        self.bobAmplitudeMax = ToNumber(self.bobAmplitudeMax, 3.0)
        self.bobSpeedMin = ToNumber(self.bobSpeedMin, 0.5)
        self.bobSpeedMax = ToNumber(self.bobSpeedMax, 1.5)

        if self.spawnDistanceMax < self.spawnDistanceMin then
            local tmp = self.spawnDistanceMin
            self.spawnDistanceMin = self.spawnDistanceMax
            self.spawnDistanceMax = tmp
        end

        if self.scaleMax < self.scaleMin then
            local tmp = self.scaleMin
            self.scaleMin = self.scaleMax
            self.scaleMax = tmp
        end

        self._modelList = SplitCSV(self.models)
        if #self._modelList == 0 then
            self._modelList = {"cube.obj"}
        end

        self._renderComponents = {}
        for _, model in ipairs(self._modelList) do
            local rc = CreateRenderComponent(self.shader, Trim(model))
            table.insert(self._renderComponents, rc)
        end

        self._activeProps = {}
        self._spawnAccumulatorMs = 0.0
        self._timeMs = 0.0

        local initial = math.min(8, self.maxProps)
        for _ = 1, initial do
            self:_SpawnProp()
        end
    end,

    process = function(self, deltaMs)
        if not self.enabled then
            return
        end

        if not GameManager or not GameManager.camera then
            return
        end

        local deltaSec = deltaMs * 0.001
        self._timeMs = self._timeMs + deltaMs
        local timeSec = self._timeMs * 0.001

        local moveDist = self.speed * deltaSec * self.travelSign

        for i = #self._activeProps, 1, -1 do
            local p = self._activeProps[i]
            local t = GetTransform(p.id)
            if t then
                MoveEntityAlongCameraFront(p.id, moveDist)

                if p.bobAmplitude > 0.0 then
                    t.Pos.y = p.baseY + math.sin(timeSec * p.bobSpeed + p.bobPhase) * p.bobAmplitude
                end

                local distAlongFront = DistanceAlongCameraFront(p.id)
                if self.travelSign > 0.0 then
                    if distAlongFront > self.despawnDistance then
                        DestroyEntity(p.id)
                        table.remove(self._activeProps, i)
                    end
                else
                    if distAlongFront < -self.despawnDistance then
                        DestroyEntity(p.id)
                        table.remove(self._activeProps, i)
                    end
                end
            else
                table.remove(self._activeProps, i)
            end
        end

        local intervalMs = (self.spawnRate > 0.0) and (1000.0 / self.spawnRate) or 0.0
        if intervalMs > 0.0 and #self._activeProps < self.maxProps then
            self._spawnAccumulatorMs = self._spawnAccumulatorMs + deltaMs
            while self._spawnAccumulatorMs >= intervalMs and #self._activeProps < self.maxProps do
                self._spawnAccumulatorMs = self._spawnAccumulatorMs - intervalMs
                self:_SpawnProp()
            end
        end
    end,

    _PickColor = function(self)
        local palette = {
            vec3(1.0, 0.0, 0.8),
            vec3(0.0, 0.9, 1.0),
            vec3(1.0, 0.8, 0.0),
            vec3(0.6, 0.1, 0.9),
            vec3(0.9, 0.2, 0.6)
        }
        local c = palette[math.random(#palette)]
        return vec4(c.x, c.y, c.z, 1.0)
    end,

    _SpawnProp = function(self)
        local dist = RandRange(self.spawnDistanceMin, self.spawnDistanceMax)
        local lateral = RandRange(-self.lateralRange, self.lateralRange)
        local vertical = RandRange(-self.verticalRange, self.verticalRange)

        local pos = ComputeCameraSpawnPosition(dist, lateral, vertical, self.baseYOffset)

        local entity = RegisterEntity()
        if self.__entityId then
            AddChild(self.__entityId, entity)
        end

        local t = GetTransform(entity)
        t.Pos = pos

        local scale = RandRange(self.scaleMin, self.scaleMax)
        t.Scale = vec3(scale, scale, scale)
        t.Color = self:_PickColor()

        local rc = self._renderComponents[math.random(#self._renderComponents)]
        RegisterRenderComponent(entity, rc)

        local bobAmplitude = RandRange(self.bobAmplitudeMin, self.bobAmplitudeMax)
        local bobSpeed = RandRange(self.bobSpeedMin, self.bobSpeedMax)
        local bobPhase = RandRange(0.0, 6.28318)

        table.insert(self._activeProps, {
            id = entity,
            baseY = pos.y,
            bobAmplitude = bobAmplitude,
            bobSpeed = bobSpeed,
            bobPhase = bobPhase
        })
    end
}
