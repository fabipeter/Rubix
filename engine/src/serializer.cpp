#include "rubix/serializer.hpp"
#include <cctype>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <variant>

namespace rubix {

namespace {

std::string jsonEscape(const std::string& s) {
    std::ostringstream oss;
    for (unsigned char c : s) {
        switch (c) {
            case '\"': oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\n': oss << "\\n"; break;
            case '\r': oss << "\\r"; break;
            case '\t': oss << "\\t"; break;
            default:
                if (c < 0x20) {
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0') << (int)c << std::dec;
                } else {
                    oss << static_cast<char>(c);
                }
        }
    }
    return oss.str();
}

struct JsonVal {
    using Object = std::unordered_map<std::string, JsonVal>;
    using Array = std::vector<JsonVal>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data = nullptr;

    bool isObj() const { return std::holds_alternative<Object>(data); }
    bool isArr() const { return std::holds_alternative<Array>(data); }
    bool isStr() const { return std::holds_alternative<std::string>(data); }
    bool isNum() const { return std::holds_alternative<double>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }

    const Object& asObj() const { return std::get<Object>(data); }
    const Array& asArr() const { return std::get<Array>(data); }
    std::string asStr(const std::string& def = "") const { return isStr() ? std::get<std::string>(data) : def; }
    double asNum(double def = 0.0) const { return isNum() ? std::get<double>(data) : def; }
    bool asBool(bool def = false) const { return isBool() ? std::get<bool>(data) : def; }

    const JsonVal* get(const std::string& k) const {
        if (!isObj()) return nullptr;
        auto& o = asObj();
        auto it = o.find(k);
        return it == o.end() ? nullptr : &it->second;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : s_(src) {}

    bool parse(JsonVal& out) {
        skipWs();
        return parseValue(out);
    }

private:
    const std::string& s_;
    size_t pos_ = 0;

    void skipWs() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }

    bool parseValue(JsonVal& out) {
        skipWs();
        if (pos_ >= s_.size()) return false;
        char c = s_[pos_];
        if (c == '{') return parseObject(out);
        if (c == '[') return parseArray(out);
        if (c == '"') {
            std::string str;
            if (!parseString(str)) return false;
            out.data = std::move(str);
            return true;
        }
        if (c == 't' && s_.compare(pos_, 4, "true") == 0) { pos_ += 4; out.data = true; return true; }
        if (c == 'f' && s_.compare(pos_, 5, "false") == 0) { pos_ += 5; out.data = false; return true; }
        if (c == 'n' && s_.compare(pos_, 4, "null") == 0) { pos_ += 4; out.data = nullptr; return true; }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parseNumber(out);
        return false;
    }

    bool parseObject(JsonVal& out) {
        ++pos_; // '{'
        JsonVal::Object obj;
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; out.data = std::move(obj); return true; }
        while (pos_ < s_.size()) {
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            JsonVal val;
            if (!parseValue(val)) return false;
            obj[std::move(key)] = std::move(val);
            skipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
            if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; out.data = std::move(obj); return true; }
            return false;
        }
        return false;
    }

    bool parseArray(JsonVal& out) {
        ++pos_; // '['
        JsonVal::Array arr;
        skipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; out.data = std::move(arr); return true; }
        while (pos_ < s_.size()) {
            JsonVal val;
            if (!parseValue(val)) return false;
            arr.push_back(std::move(val));
            skipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
            if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; out.data = std::move(arr); return true; }
            return false;
        }
        return false;
    }

    bool parseString(std::string& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\' && pos_ < s_.size()) {
                char esc = s_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parseNumber(JsonVal& out) {
        size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[pos_])) ||
               s_[pos_] == '.' || s_[pos_] == 'e' || s_[pos_] == 'E' || s_[pos_] == '+' || s_[pos_] == '-')) {
            if ((s_[pos_] == '+' || s_[pos_] == '-') && pos_ > start && s_[pos_ - 1] != 'e' && s_[pos_ - 1] != 'E') break;
            ++pos_;
        }
        try {
            out.data = std::stod(s_.substr(start, pos_ - start));
            return true;
        } catch (...) {
            return false;
        }
    }
};

Vec3 readVec3(const JsonVal* v, Vec3 def = {}) {
    if (!v || !v->isArr() || v->asArr().size() < 3) return def;
    auto& a = v->asArr();
    return {static_cast<float>(a[0].asNum()), static_cast<float>(a[1].asNum()), static_cast<float>(a[2].asNum())};
}

Color3 readColor3(const JsonVal* v, Color3 def = {}) {
    if (!v || !v->isArr() || v->asArr().size() < 3) return def;
    auto& a = v->asArr();
    float r = static_cast<float>(a[0].asNum());
    float g = static_cast<float>(a[1].asNum());
    float b = static_cast<float>(a[2].asNum());
    if (r > 1.0f || g > 1.0f || b > 1.0f) {
        return Color3::fromRGB((int)r, (int)g, (int)b);
    }
    return {r, g, b};
}

void writeInstance(std::ostringstream& oss, const InstancePtr& inst) {
    oss << "{\"className\":\"" << jsonEscape(inst->className()) << "\","
        << "\"name\":\"" << jsonEscape(inst->name()) << "\"";

    if (auto p = std::dynamic_pointer_cast<Part>(inst)) {
        oss << ",\"position\":[" << p->position.x << "," << p->position.y << "," << p->position.z << "]"
            << ",\"size\":[" << p->size.x << "," << p->size.y << "," << p->size.z << "]"
            << ",\"rotation\":[" << p->rotation.x << "," << p->rotation.y << "," << p->rotation.z << "]"
            << ",\"color\":[" << p->color.r255() << "," << p->color.g255() << "," << p->color.b255() << "]"
            << ",\"transparency\":" << p->transparency
            << ",\"anchored\":" << (p->anchored ? "true" : "false")
            << ",\"canCollide\":" << (p->canCollide ? "true" : "false")
            << ",\"shape\":" << static_cast<int>(p->shape)
            << ",\"material\":" << static_cast<int>(p->material)
            << ",\"isKillBrick\":" << (p->isKillBrick ? "true" : "false");
    } else if (auto sc = std::dynamic_pointer_cast<Script>(inst)) {
        oss << ",\"source\":\"" << jsonEscape(sc->source) << "\""
            << ",\"disabled\":" << (sc->disabled ? "true" : "false");
    }

    if (!inst->children().empty()) {
        oss << ",\"children\":[";
        for (size_t i = 0; i < inst->children().size(); ++i) {
            if (i > 0) oss << ",";
            writeInstance(oss, inst->children()[i]);
        }
        oss << "]";
    }
    oss << "}";
}

InstancePtr readInstance(const JsonVal& obj) {
    if (!obj.isObj()) return nullptr;
    std::string cls = obj.get("className") ? obj.get("className")->asStr("Instance") : "Instance";
    std::string name = obj.get("name") ? obj.get("name")->asStr(cls) : cls;
    auto inst = DataModel::createInstance(cls);
    inst->setName(name);

    if (auto p = std::dynamic_pointer_cast<Part>(inst)) {
        p->position = readVec3(obj.get("position"), p->position);
        p->size = readVec3(obj.get("size"), p->size);
        p->rotation = readVec3(obj.get("rotation"), p->rotation);
        p->color = readColor3(obj.get("color"), p->color);
        if (auto v = obj.get("transparency")) p->transparency = static_cast<float>(v->asNum(0.0));
        if (auto v = obj.get("anchored")) p->anchored = v->asBool(true);
        if (auto v = obj.get("canCollide")) p->canCollide = v->asBool(true);
        if (auto v = obj.get("shape")) p->shape = static_cast<PartShape>(static_cast<int>(v->asNum(0)));
        if (auto v = obj.get("material")) p->material = static_cast<PartMaterial>(static_cast<int>(v->asNum(0)));
        if (auto v = obj.get("isKillBrick")) p->isKillBrick = v->asBool(false);
    } else if (auto sc = std::dynamic_pointer_cast<Script>(inst)) {
        if (auto v = obj.get("source")) sc->source = v->asStr("");
        if (auto v = obj.get("disabled")) sc->disabled = v->asBool(false);
    }

    if (auto ch = obj.get("children"); ch && ch->isArr()) {
        for (const auto& childVal : ch->asArr()) {
            if (auto childInst = readInstance(childVal)) {
                childInst->setParent(inst);
            }
        }
    }
    return inst;
}

} // namespace

std::string PlaceSerializer::serializeToJson(const DataModel& dm) {
    std::ostringstream oss;
    oss << "{"
        << "\"placeId\":" << dm.placeId << ","
        << "\"placeName\":\"" << jsonEscape(dm.placeName) << "\","
        << "\"placeDescription\":\"" << jsonEscape(dm.placeDescription) << "\","
        << "\"lighting\":{"
        << "\"clockTime\":" << dm.lighting->clockTime << ","
        << "\"brightness\":" << dm.lighting->brightness << ","
        << "\"skyColor\":[" << dm.lighting->skyColor.r255() << "," << dm.lighting->skyColor.g255() << "," << dm.lighting->skyColor.b255() << "]"
        << "},"
        << "\"workspace\":[";
    for (size_t i = 0; i < dm.workspace->children().size(); ++i) {
        if (i > 0) oss << ",";
        writeInstance(oss, dm.workspace->children()[i]);
    }
    oss << "],\"serverScriptService\":[";
    for (size_t i = 0; i < dm.serverScriptService->children().size(); ++i) {
        if (i > 0) oss << ",";
        writeInstance(oss, dm.serverScriptService->children()[i]);
    }
    oss << "]}";
    return oss.str();
}

bool PlaceSerializer::deserializeFromJson(const std::string& json, DataModel& dm, std::string* errorOut) {
    JsonParser parser(json);
    JsonVal root;
    if (!parser.parse(root) || !root.isObj()) {
        if (errorOut) *errorOut = "Invalid JSON format";
        return false;
    }

    dm.clearWorkspace();
    if (auto v = root.get("placeId")) dm.placeId = static_cast<uint64_t>(v->asNum(0));
    if (auto v = root.get("placeName")) dm.placeName = v->asStr("Untitled Place");
    if (auto v = root.get("placeDescription")) dm.placeDescription = v->asStr("");

    if (auto l = root.get("lighting"); l && l->isObj()) {
        if (auto v = l->get("clockTime")) dm.lighting->clockTime = static_cast<float>(v->asNum(14.0));
        if (auto v = l->get("brightness")) dm.lighting->brightness = static_cast<float>(v->asNum(1.0));
        dm.lighting->skyColor = readColor3(l->get("skyColor"), dm.lighting->skyColor);
    }

    if (auto ws = root.get("workspace"); ws && ws->isArr()) {
        for (const auto& item : ws->asArr()) {
            if (auto inst = readInstance(item)) {
                inst->setParent(dm.workspace);
            }
        }
    }

    if (auto sss = root.get("serverScriptService"); sss && sss->isArr()) {
        for (const auto& item : sss->asArr()) {
            if (auto inst = readInstance(item)) {
                inst->setParent(dm.serverScriptService);
            }
        }
    }
    return true;
}

bool PlaceSerializer::saveToFile(const DataModel& dm, const std::string& path) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return false;
    ofs << serializeToJson(dm);
    return ofs.good();
}

bool PlaceSerializer::loadFromFile(const std::string& path, DataModel& dm, std::string* errorOut) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (errorOut) *errorOut = "Could not open file: " + path;
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return deserializeFromJson(oss.str(), dm, errorOut);
}

std::string PlaceSerializer::serializeAvatarJson(const AvatarAppearance& av) {
    std::ostringstream oss;
    oss << "{"
        << "\"headColor\":[" << av.headColor.r255() << "," << av.headColor.g255() << "," << av.headColor.b255() << "],"
        << "\"torsoColor\":[" << av.torsoColor.r255() << "," << av.torsoColor.g255() << "," << av.torsoColor.b255() << "],"
        << "\"leftArmColor\":[" << av.leftArmColor.r255() << "," << av.leftArmColor.g255() << "," << av.leftArmColor.b255() << "],"
        << "\"rightArmColor\":[" << av.rightArmColor.r255() << "," << av.rightArmColor.g255() << "," << av.rightArmColor.b255() << "],"
        << "\"leftLegColor\":[" << av.leftLegColor.r255() << "," << av.leftLegColor.g255() << "," << av.leftLegColor.b255() << "],"
        << "\"rightLegColor\":[" << av.rightLegColor.r255() << "," << av.rightLegColor.g255() << "," << av.rightLegColor.b255() << "],"
        << "\"hatType\":\"" << jsonEscape(av.hatType) << "\","
        << "\"hatColor\":[" << av.hatColor.r255() << "," << av.hatColor.g255() << "," << av.hatColor.b255() << "]"
        << "}";
    return oss.str();
}

AvatarAppearance PlaceSerializer::deserializeAvatarJson(const std::string& json) {
    AvatarAppearance av;
    JsonParser parser(json);
    JsonVal root;
    if (!parser.parse(root) || !root.isObj()) return av;
    av.headColor = readColor3(root.get("headColor"), av.headColor);
    av.torsoColor = readColor3(root.get("torsoColor"), av.torsoColor);
    av.leftArmColor = readColor3(root.get("leftArmColor"), av.leftArmColor);
    av.rightArmColor = readColor3(root.get("rightArmColor"), av.rightArmColor);
    av.leftLegColor = readColor3(root.get("leftLegColor"), av.leftLegColor);
    av.rightLegColor = readColor3(root.get("rightLegColor"), av.rightLegColor);
    if (auto v = root.get("hatType")) av.hatType = v->asStr("none");
    av.hatColor = readColor3(root.get("hatColor"), av.hatColor);
    return av;
}

} // namespace rubix
