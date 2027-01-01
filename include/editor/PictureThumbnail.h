/** @file PictureThumbnail.h Small copies of picture files that a page can show. */
#pragma once

#include <yaml-cpp/yaml.h>

#include <map>
#include <string>

class ResourceFolders;

/**
 * @brief Makes pictures small enough for the editor's page, and keeps them
 *
 * The page draws pictures only from `data:` addresses and doesn't smooth them, so these have the size they show at.
 */
class PictureThumbnail
{
public:
    /**
     * @brief An address for an `img` with one frame of a picture in it, or empty if there is no such picture
     * @param picture A file, or the fields of a Sprite component
     * @param size Longer side in pixels of the screen. Smaller pictures keep their size.
     */
    const std::string &Get(const ResourceFolders &resources, const YAML::Node &picture, int size);

private:
    std::map<std::string, std::string> m_known; ///< By file, time it was saved, frame and size
};
