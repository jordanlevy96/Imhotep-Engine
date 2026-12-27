-- GameMusic.lua
-- Loops the first music file (by name) in MUSIC_FOLDER from startup. With no file there, the game is silent.

local MUSIC_FOLDER = "games/vaporqube/audio/music/"

local GameMusic = {
    _contract = {
        role = "music",
        needs = {"audio"}
    }
}

function GameMusic:init(ctx)
    self.audio = ctx.audio
    local file = self.audio.ListFiles(MUSIC_FOLDER)[1]
    if file then
        self.audio.PlayMusic(MUSIC_FOLDER .. file)
    end
end

function GameMusic:setPaused(paused)
    if paused then
        self.audio.PauseMusic()
    else
        self.audio.ResumeMusic()
    end
end

return GameMusic
