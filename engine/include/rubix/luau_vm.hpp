#pragma once

#include "rubix/datamodel.hpp"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>

namespace rubix {

enum class LogLevel { Info, Warn, Error };

struct LogEntry {
    LogLevel level;
    std::string message;
};

struct LuaTable;
struct LuaClosure;
struct LuaValue;

using LuaNativeFn = std::function<LuaValue(const std::vector<LuaValue>&)>;

struct LuaSignalObj {
    std::function<void(const std::shared_ptr<LuaClosure>&)> connectFn;
};

struct LuaValue {
    enum class Type { Null, Bool, Number, String, Table, Closure, NativeFn, Instance, Vec3, Color3, CFrame, Signal };

    Type type = Type::Null;
    bool bVal = false;
    double nVal = 0.0;
    std::string sVal;
    std::shared_ptr<LuaTable> tVal;
    std::shared_ptr<LuaClosure> cVal;
    LuaNativeFn fnVal;
    InstancePtr iVal;
    Vec3 v3Val{};
    Color3 colVal{};
    CFrame cfVal{};
    std::shared_ptr<LuaSignalObj> sigVal;

    static LuaValue nullVal() { return {}; }
    static LuaValue boolean(bool b) { LuaValue v; v.type = Type::Bool; v.bVal = b; return v; }
    static LuaValue number(double n) { LuaValue v; v.type = Type::Number; v.nVal = n; return v; }
    static LuaValue string(std::string s) { LuaValue v; v.type = Type::String; v.sVal = std::move(s); return v; }
    static LuaValue table(std::shared_ptr<LuaTable> t) { LuaValue v; v.type = Type::Table; v.tVal = std::move(t); return v; }
    static LuaValue closure(std::shared_ptr<LuaClosure> c) { LuaValue v; v.type = Type::Closure; v.cVal = std::move(c); return v; }
    static LuaValue nativeFn(LuaNativeFn f) { LuaValue v; v.type = Type::NativeFn; v.fnVal = std::move(f); return v; }
    static LuaValue instance(InstancePtr i) { LuaValue v; v.type = Type::Instance; v.iVal = std::move(i); return v; }
    static LuaValue vec3(Vec3 vec) { LuaValue v; v.type = Type::Vec3; v.v3Val = vec; return v; }
    static LuaValue color3(Color3 col) { LuaValue v; v.type = Type::Color3; v.colVal = col; return v; }
    static LuaValue cframe(CFrame cf) { LuaValue v; v.type = Type::CFrame; v.cfVal = cf; return v; }
    static LuaValue signal(std::shared_ptr<LuaSignalObj> s) { LuaValue v; v.type = Type::Signal; v.sigVal = std::move(s); return v; }

    bool isTruthy() const {
        if (type == Type::Null) return false;
        if (type == Type::Bool) return bVal;
        return true;
    }

    std::string toString() const;
};

struct LuaTable {
    std::unordered_map<std::string, LuaValue> map;
    std::vector<LuaValue> array;
};

class LuauVM {
public:
    explicit LuauVM(std::shared_ptr<DataModel> dm);
    ~LuauVM();

    void setLogCallback(std::function<void(LogLevel, const std::string&)> cb);

    // Run a single snippet synchronously (for testing or one-shot scripts)
    bool executeSync(const std::string& source, const std::string& chunkName = "Script", InstancePtr scriptInst = nullptr, std::string* errorOut = nullptr);

    // Start all enabled Script instances in DataModel (Workspace + ServerScriptService)
    void startAllScripts();

    // Advance simulation clock and wake scripts waiting on task.wait()
    void step(float dt);

    // Stop all running scripts cleanly
    void stopAll();

    // Access accumulated logs
    std::vector<LogEntry> getLogs();
    void clearLogs();

    // Internal helpers for VM execution
    void emitLog(LogLevel level, const std::string& msg);
    bool waitSeconds(double seconds);
    bool isStopping() const { return stopping_.load(); }
    std::shared_ptr<DataModel> dataModel() const { return dm_; }

private:
    std::shared_ptr<DataModel> dm_;
    std::function<void(LogLevel, const std::string&)> logCb_;
    std::mutex logMutex_;
    std::vector<LogEntry> logs_;

    std::mutex vmMutex_;
    std::condition_variable cv_;
    double simTime_ = 0.0;
    std::atomic<bool> stopping_{false};
    std::vector<std::thread> scriptThreads_;
    std::vector<SignalConnection> signalConnections_;

    void spawnScriptThread(const std::shared_ptr<Script>& script);
};

} // namespace rubix
