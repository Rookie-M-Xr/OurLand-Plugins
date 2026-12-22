#ifndef OURLAND_PLUGIN_SDK_HPP
#define OURLAND_PLUGIN_SDK_HPP

/**
 * @file plugin_sdk.hpp
 * @brief OurLand D2 独立进程插件 Header-only 现代 C++17 开发 SDK。
 *
 * 特点：
 * - 零第三方依赖（仅依赖 C++17 标准库，无需 Qt、无需 OurLand 内部头文件）；
 * - 内置 stdin/stdout UTF-8 JSON Lines 编解码、64 KiB 单行安全校验；
 * - 内置 ABI 兼容性检查（调用 abi_version.h 中的 ourland_check_abi_compatibility）；
 * - 完整封装 initialize / refresh / action / settings_updated / shutdown 生命周期；
 * - 提供声明式 UI Payload 构建辅助函数，开箱即用。
 */

#include "abi_version.h"
#include "protocol.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>

#ifdef _WIN32
#  include <fcntl.h>
#  include <io.h>
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

namespace ourland {

/** 轻量级 JSON 工具（无外部依赖，满足插件协议序列化与字段提取） */
namespace json {

inline std::string escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 16);
    for (unsigned char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b";  break;
        case '\f': out += "\\f";  break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
            if (c >= 0x20) {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

inline std::string quote(const std::string &s)
{
    return "\"" + escape(s) + "\"";
}

inline std::size_t findKeyValueStart(const std::string &raw, const std::string &key)
{
    const std::string needle = "\"" + key + "\"";
    std::size_t pos = 0;
    while ((pos = raw.find(needle, pos)) != std::string::npos) {
        pos += needle.size();
        while (pos < raw.size() && std::isspace(static_cast<unsigned char>(raw[pos])))
            ++pos;
        if (pos < raw.size() && raw[pos] == ':') {
            ++pos;
            while (pos < raw.size() && std::isspace(static_cast<unsigned char>(raw[pos])))
                ++pos;
            return pos;
        }
    }
    return std::string::npos;
}

inline std::string getString(const std::string &raw, const std::string &key, const std::string &fallback = {})
{
    std::size_t pos = findKeyValueStart(raw, key);
    if (pos == std::string::npos || pos >= raw.size() || raw[pos] != '"')
        return fallback;
    ++pos;
    std::string out;
    while (pos < raw.size()) {
        char c = raw[pos++];
        if (c == '\\' && pos < raw.size()) {
            char next = raw[pos++];
            switch (next) {
            case '"':  out.push_back('"');  break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/');  break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            default:   out.push_back(next); break;
            }
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

inline int64_t getInt(const std::string &raw, const std::string &key, int64_t fallback = 0)
{
    std::size_t pos = findKeyValueStart(raw, key);
    if (pos == std::string::npos || pos >= raw.size())
        return fallback;
    const char *start = raw.c_str() + pos;
    char *end = nullptr;
    const long long val = std::strtoll(start, &end, 10);
    if (end == start)
        return fallback;
    return static_cast<int64_t>(val);
}

inline bool getBool(const std::string &raw, const std::string &key, bool fallback = false)
{
    std::size_t pos = findKeyValueStart(raw, key);
    if (pos == std::string::npos || pos >= raw.size())
        return fallback;
    if (raw.compare(pos, 4, "true") == 0)
        return true;
    if (raw.compare(pos, 5, "false") == 0)
        return false;
    return fallback;
}

inline std::string getObjectRaw(const std::string &raw, const std::string &key, const std::string &fallback = "{}")
{
    std::size_t pos = findKeyValueStart(raw, key);
    if (pos == std::string::npos || pos >= raw.size() || raw[pos] != '{')
        return fallback;
    int depth = 0;
    bool inStr = false;
    for (std::size_t i = pos; i < raw.size(); ++i) {
        char c = raw[i];
        if (inStr) {
            if (c == '\\' && i + 1 < raw.size()) {
                ++i;
            } else if (c == '"') {
                inStr = false;
            }
        } else {
            if (c == '"') {
                inStr = true;
            } else if (c == '{') {
                ++depth;
            } else if (c == '}') {
                --depth;
                if (depth == 0)
                    return raw.substr(pos, i - pos + 1);
            }
        }
    }
    return fallback;
}

} // namespace json

/** 宿主 initialize 握手携带的上下文信息 */
struct InitContext {
    int64_t     requestId     = 0;
    uint32_t    hostApiMajor  = OURLAND_PLUGIN_ABI_MAJOR;
    uint32_t    hostApiMinor  = 0;  /**< 当前宿主未发送该字段时默认为 0 */
    uint32_t    hostApiPatch  = 0;
    uint64_t    hostCapsMask  = OURLAND_HOST_DEFAULT_CAPS_V1_0;
    std::string hostVersion;        /**< 如 "1.2.2" */
    std::string pluginId;
    std::string settingsJson  = "{}";
};

/** 刷新请求 */
struct RefreshRequest {
    int64_t     requestId = 0;
    std::string reason    = "manual";
};

/** 用户在卡片/窗口点击按钮触发的动作请求 */
struct ActionRequest {
    int64_t     requestId = 0;
    std::string actionId;
    std::string payloadJson = "{}";
};

/** 插件通过 publish 消息向宿主推送的载荷（对应 PluginTypes.h: PluginPayload） */
struct PublishPayload {
    std::string title;
    std::string summary;
    std::string dataJson               = "{}"; /**< 任意 JSON 对象字符串 */
    std::string uiJson                 = "";   /**< 可选：声明式 UI Schema JSON 对象 */
    std::string capsuleToast           = "";   /**< 可选：胶囊临时提醒文案 */
    int         capsuleToastDurationMs = static_cast<int>(OURLAND_CAPSULE_TOAST_DEFAULT_MS);
    std::string capsuleSlot            = "";   /**< 可选：胶囊常驻位短文案 */
    std::string capsuleSlotColor       = "";   /**< 可选：胶囊常驻位颜色（如 "#38bdf8"） */
};

/** 宿主通信通道：封装单行 64 KiB 安全校验与即时刷新 */
class HostChannel {
public:
    explicit HostChannel(std::ostream &out = std::cout) : m_out(out) {}

    bool sendRawLine(const std::string &jsonLine)
    {
        if (jsonLine.size() + 1 > OURLAND_MAX_MESSAGE_BYTES) {
            std::cerr << "[ourland-sdk] outgoing message exceeds 64 KiB limit ("
                      << jsonLine.size() << " bytes)\n";
            return false;
        }
        m_out << jsonLine << '\n';
        m_out.flush();
        return static_cast<bool>(m_out);
    }

    bool sendInitialized(int64_t id, bool ok, const std::string &message = {})
    {
        std::ostringstream oss;
        oss << "{\"type\":\"" << OURLAND_MSG_PLUGIN_INITIALIZED << "\""
            << ",\"id\":" << id
            << ",\"ok\":" << (ok ? "true" : "false")
            << ",\"abiVersion\":\"" << OURLAND_PLUGIN_ABI_VERSION_STR << "\"";
        if (!message.empty())
            oss << ",\"message\":" << json::quote(message);
        oss << "}";
        return sendRawLine(oss.str());
    }

    bool publish(int64_t id, const PublishPayload &p)
    {
        const int clampedToastMs = std::max(
            static_cast<int>(OURLAND_CAPSULE_TOAST_MIN_MS),
            std::min(p.capsuleToastDurationMs, static_cast<int>(OURLAND_CAPSULE_TOAST_MAX_MS)));

        std::ostringstream oss;
        oss << "{\"type\":\"" << OURLAND_MSG_PLUGIN_PUBLISH << "\""
            << ",\"id\":" << id
            << ",\"title\":" << json::quote(p.title)
            << ",\"summary\":" << json::quote(p.summary)
            << ",\"data\":" << (p.dataJson.empty() ? "{}" : p.dataJson);
        if (!p.uiJson.empty())
            oss << ",\"ui\":" << p.uiJson;
        if (!p.capsuleToast.empty()) {
            oss << ",\"capsuleToast\":" << json::quote(p.capsuleToast)
                << ",\"capsuleToastDurationMs\":" << clampedToastMs;
        }
        if (!p.capsuleSlot.empty())
            oss << ",\"capsuleSlot\":" << json::quote(p.capsuleSlot);
        if (!p.capsuleSlotColor.empty())
            oss << ",\"capsuleSlotColor\":" << json::quote(p.capsuleSlotColor);
        oss << "}";
        return sendRawLine(oss.str());
    }

    bool sendError(int64_t id, const std::string &message)
    {
        std::ostringstream oss;
        oss << "{\"type\":\"" << OURLAND_MSG_PLUGIN_ERROR << "\""
            << ",\"id\":" << id
            << ",\"message\":" << json::quote(message)
            << "}";
        return sendRawLine(oss.str());
    }

    bool sendShutdownAck(int64_t id)
    {
        std::ostringstream oss;
        oss << "{\"type\":\"" << OURLAND_MSG_PLUGIN_SHUTDOWN_ACK << "\""
            << ",\"id\":" << id << "}";
        return sendRawLine(oss.str());
    }

    /** 诊断日志统一写往 stderr，绝不污染 stdout JSON Lines 协议通道 */
    void logStderr(const std::string &msg) const
    {
        std::cerr << msg << std::endl;
    }

private:
    std::ostream &m_out;
};

/**
 * @brief 插件基类（进程内 C++17 业务抽象，外部只需继承并覆写所需回调）。
 *
 * 注意：该基类仅存在于插件自身进程内部，不跨越 DLL ABI 边界；
 * 真正跨越宿主与插件边界的是 stdin/stdout JSON Lines 协议。
 */
class PluginBase {
public:
    virtual ~PluginBase() = default;

    /** 声明本插件的 ABI 需求（默认要求 ABI Major=1, Minor>=0） */
    virtual OurLandAbiRequirement abiRequirement() const
    {
        OurLandAbiRequirement req{};
        req.struct_size        = sizeof(OurLandAbiRequirement);
        req.abi_major          = OURLAND_PLUGIN_ABI_MAJOR;
        req.min_abi_minor      = 0u;
        req.max_abi_minor      = 0u;
        req.required_caps_mask = OURLAND_CAP_D2_JSONLINES;
        return req;
    }

    /** 握手初始化回调：返回 true 表示初始化成功，false 则拒绝运行并返回 errorMessage */
    virtual bool onInitialize(const InitContext &ctx, std::string &errorMessage)
    {
        (void)ctx;
        (void)errorMessage;
        return true;
    }

    /** 宿主触发刷新（打开卡片/点击刷新/定时轮询） */
    virtual void onRefresh(const RefreshRequest &req, HostChannel &host) = 0;

    /** 宿主透传 UI 按钮动作（可选覆写） */
    virtual void onAction(const ActionRequest &req, HostChannel &host)
    {
        host.sendError(req.requestId, "Unsupported action: " + req.actionId);
    }

    /** 用户在插件管理页修改设置后触发（可选覆写） */
    virtual void onSettingsUpdated(const std::string &settingsJson, HostChannel &host)
    {
        (void)settingsJson;
        (void)host;
    }

    /** 优雅退出回调：必须在此释放线程、句柄、临时文件等所有资源 */
    virtual void onShutdown() {}
};

/**
 * @brief 运行插件主循环，直到收到 shutdown 消息或 stdin 关闭 (EOF)。
 * @return 进程退出码（0 表示正常退出，2 表示 ABI 不兼容拒绝启动）。
 */
inline int runPlugin(PluginBase &plugin,
                     std::istream &in = std::cin,
                     std::ostream &out = std::cout)
{
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    SetConsoleOutputCP(CP_UTF8);
#endif

    HostChannel host(out);
    std::string line;
    int exitCode = 0;

    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;

        const std::string type = json::getString(line, "type");
        const int64_t id = json::getInt(line, "id", 0);

        if (type == OURLAND_MSG_HOST_INITIALIZE) {
            InitContext ctx;
            ctx.requestId    = id;
            ctx.hostApiMajor = static_cast<uint32_t>(json::getInt(line, "apiVersion", 0));
            ctx.hostApiMinor = static_cast<uint32_t>(json::getInt(line, "abiMinor", 0));
            ctx.hostApiPatch = static_cast<uint32_t>(json::getInt(line, "abiPatch", 0));
            const int64_t capsRaw = json::getInt(line, "capabilitiesMask", -1);
            ctx.hostCapsMask = (capsRaw >= 0)
                ? static_cast<uint64_t>(capsRaw)
                : OURLAND_HOST_DEFAULT_CAPS_V1_0;
            ctx.hostVersion  = json::getString(line, "hostVersion");
            ctx.pluginId     = json::getString(line, "pluginId");
            ctx.settingsJson = json::getObjectRaw(line, "settings", "{}");

            OurLandHostAbiInfo hostAbi{};
            hostAbi.struct_size         = sizeof(OurLandHostAbiInfo);
            hostAbi.abi_major           = ctx.hostApiMajor;
            hostAbi.abi_minor           = ctx.hostApiMinor;
            hostAbi.abi_patch           = ctx.hostApiPatch;
            hostAbi.supported_caps_mask = ctx.hostCapsMask;

            const OurLandAbiRequirement req = plugin.abiRequirement();
            const OurLandAbiCompatResult compat = ourland_check_abi_compatibility(&hostAbi, &req);
            if (!ourland_abi_compat_is_allowed(compat)) {
                const std::string reason = std::string("ABI incompatible: ") + ourland_abi_compat_reason(compat);
                host.sendInitialized(id, false, reason);
                exitCode = 2;
                break;
            }

            std::string errMsg;
            if (!plugin.onInitialize(ctx, errMsg)) {
                host.sendInitialized(id, false, errMsg.empty() ? "Plugin initialization failed" : errMsg);
                exitCode = 1;
                break;
            }
            host.sendInitialized(id, true, ourland_abi_compat_reason(compat));
        } else if (type == OURLAND_MSG_HOST_REFRESH) {
            RefreshRequest req;
            req.requestId = id;
            req.reason = json::getString(line, "reason", "manual");
            plugin.onRefresh(req, host);
        } else if (type == OURLAND_MSG_HOST_ACTION) {
            ActionRequest req;
            req.requestId   = id;
            req.actionId    = json::getString(line, "actionId");
            req.payloadJson = json::getObjectRaw(line, "payload", "{}");
            plugin.onAction(req, host);
        } else if (type == OURLAND_MSG_HOST_SETTINGS_UPDATED) {
            const std::string settings = json::getObjectRaw(line, "settings", "{}");
            plugin.onSettingsUpdated(settings, host);
        } else if (type == OURLAND_MSG_HOST_SHUTDOWN) {
            plugin.onShutdown();
            host.sendShutdownAck(id);
            break;
        }
    }

    plugin.onShutdown();
    return exitCode;
}

inline unsigned long currentProcessId()
{
#ifdef _WIN32
    return static_cast<unsigned long>(GetCurrentProcessId());
#else
    return 0ul;
#endif
}

} // namespace ourland

#endif /* OURLAND_PLUGIN_SDK_HPP */
