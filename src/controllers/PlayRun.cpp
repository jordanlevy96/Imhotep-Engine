/** @file PlayRun.cpp Headless play runs with a log (imhotep --play). */
#include "controllers/PlayRun.h"
#include "controllers/Game.h"
#include "util/Logger.h"
#include "util/PlayLog.h"

#include <exception>
#include <iomanip>
#include <memory>
#include <sstream>
#include <vector>

namespace
{
    struct NamedObject
    {
        EntityID id;
        std::string name;
        glm::vec3 position;
    };

    /// Objects with a name of their own; entities created without one are named by their ID.
    std::vector<NamedObject> ListNamedObjects(Registry &registry)
    {
        std::vector<NamedObject> objects;
        for (const EntityID id : registry.GetAllEntities())
        {
            const std::string &name = registry.GetEntityName(id);
            if (name != std::to_string(id))
            {
                objects.push_back({id, name, registry.GetComponent<Transform>(id).Pos});
            }
        }
        return objects;
    }

    std::string FormatPosition(const glm::vec3 &position)
    {
        std::ostringstream text;
        text << std::fixed << std::setprecision(3) << '(' << position.x << ", " << position.y << ", " << position.z << ')';
        return text.str();
    }

    void WriteObjectChanges(Registry &registry, const std::vector<NamedObject> &before, std::ostream &out)
    {
        for (const auto &object : before)
        {
            if (!registry.IsEntityAlive(object.id))
            {
                out << "removed: " << object.name << '\n';
                continue;
            }
            const glm::vec3 now = registry.GetComponent<Transform>(object.id).Pos;
            if (now != object.position)
            {
                out << "moved: " << object.name << ' ' << FormatPosition(object.position) << " -> "
                    << FormatPosition(now) << '\n';
            }
        }
    }
}

bool RunPlay(Game &game, const PlayRunOptions &options, std::ostream &out)
{
    auto &logger = imhotep::Logger::GetInstance();
    const auto log = std::make_shared<PlayLog>(out);
    logger.ReplaceConsoleSink(log);

    WindowManager &window = WindowManager::GetInstance();
    window.SetHidden(true);
    window.EnableTestInputOverrides(true);
    game.SetTestMode(true);
    game.SetRandomSeed(options.seed);
    if (!options.scenePath.empty())
    {
        game.SetSceneOverride(options.scenePath);
    }

    out << "play: " << (options.scenePath.empty() ? "the game's start scene" : options.scenePath) << ", "
        << options.ticks << " ticks, seed " << options.seed << '\n';

    bool loaded = false;
    int ticksRun = 0;
    std::string uncaught;
    std::ostringstream changes; // Held back until Shutdown() has stopped every thread that can log to out.
    try
    {
        loaded = game.Initialize(options.configPath);
        if (loaded)
        {
            const auto before = ListNamedObjects(*game.registry);
            const size_t entitiesBefore = game.registry->GetEntityCount();
            ticksRun = game.PlayTicks(options.ticks, [&](int tick)
            {
                logger.Flush();
                log->BeginTick(tick);
            });
            WriteObjectChanges(*game.registry, before, changes);
            changes << "entities: " << entitiesBefore << " at the start, " << game.registry->GetEntityCount() << " at the end\n";
        }
    }
    catch (const std::exception &error)
    {
        uncaught = error.what();
    }
    if (logger.GetLogger() != nullptr) // Null if the config never loaded, so nothing was started.
    {
        game.Shutdown();
        logger.Flush();
    }

    if (!uncaught.empty())
    {
        log->Write(quill::LogLevel::Critical, "Uncaught exception ended the run: " + uncaught);
    }
    log->WriteRepeats();
    out << changes.str();

    const int errors = log->GetErrorCount();
    out << "result: " << (loaded && errors == 0 ? "OK" : "FAILED") << ", ";
    if (!loaded)
    {
        out << "the game did not start";
    }
    else
    {
        out << ticksRun << " of " << options.ticks << " ticks";
        if (ticksRun < options.ticks && errors == 0)
        {
            out << (game.IsPaused() ? " (the game paused itself)" : " (the game closed itself)");
        }
    }
    out << ", " << errors << (errors == 1 ? " error, " : " errors, ") << log->GetWarningCount()
        << (log->GetWarningCount() == 1 ? " warning" : " warnings") << std::endl;
    return loaded && errors == 0;
}
