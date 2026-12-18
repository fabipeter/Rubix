#pragma once

#include "rubix/datamodel.hpp"
#include <string>

namespace rubix {

class PlaceSerializer {
public:
    static std::string serializeToJson(const DataModel& dm);
    static bool deserializeFromJson(const std::string& json, DataModel& dm, std::string* errorOut = nullptr);

    static bool saveToFile(const DataModel& dm, const std::string& path);
    static bool loadFromFile(const std::string& path, DataModel& dm, std::string* errorOut = nullptr);

    static std::string serializeAvatarJson(const AvatarAppearance& av);
    static AvatarAppearance deserializeAvatarJson(const std::string& json);
};

} // namespace rubix
