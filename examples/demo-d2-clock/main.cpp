#include <chrono>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>

#ifdef _WIN32
#  include <windows.h>
#endif

namespace {

unsigned long currentPid()
{
#ifdef _WIN32
    return static_cast<unsigned long>(GetCurrentProcessId());
#else
    return 0;
#endif
}

std::tm nowLocalTm()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &t);
#else
    localtime_r(&t, &tmBuf);
#endif
    return tmBuf;
}

std::string formatTime(const std::tm &tmBuf)
{
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
    return std::string(buf);
}

std::string formatDateTime(const std::tm &tmBuf)
{
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                  tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
    return std::string(buf);
}

std::string escapeJson(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (static_cast<unsigned char>(c) >= 0x20) {
            out.push_back(c);
        }
    }
    return out;
}

std::string extractJsonString(const std::string &line, const std::string &key)
{
    const std::string needle = "\"" + key + "\":\"";
    const std::size_t pos = line.find(needle);
    if (pos == std::string::npos)
        return {};
    const std::size_t start = pos + needle.size();
    std::string val;
    for (std::size_t i = start; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) {
            val.push_back(line[++i]);
        } else if (line[i] == '"') {
            return val;
        } else {
            val.push_back(line[i]);
        }
    }
    return {};
}

int extractJsonInt(const std::string &line, const std::string &key)
{
    const std::string needle = "\"" + key + "\":";
    const std::size_t pos = line.find(needle);
    if (pos == std::string::npos)
        return 0;
    std::size_t p = pos + needle.size();
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t'))
        ++p;
    int val = 0;
    while (p < line.size() && line[p] >= '0' && line[p] <= '9') {
        val = val * 10 + (line[p] - '0');
        ++p;
    }
    return val;
}

void writeLine(const std::string &json)
{
    std::cout << json << '\n' << std::flush;
}

std::string buildDualLayerUiJson(const std::string &prefix,
                                 const std::string &timeOnly,
                                 int sec,
                                 int refreshCount,
                                 int actionCount,
                                 bool hasSecret,
                                 unsigned long pid)
{
    const double sweep = (sec % 60) * 6.0;
    const std::string ep = escapeJson(prefix);
    std::ostringstream u;
    u << "{\"type\":\"col\",\"bg\":\"surface\",\"border\":\"border\",\"radius\":12,\"padding\":12,\"gap\":8,\"children\":["
      << "{\"type\":\"row\",\"gap\":8,\"children\":["
      << "{\"type\":\"icon\",\"name\":\"clock\",\"size\":16,\"color\":\"accent\"},"
      << "{\"type\":\"text\",\"text\":\"" << ep << " · " << timeOnly << "\",\"size\":10.5,\"bold\":true,\"color\":\"fg\",\"flex\":1},"
      << "{\"type\":\"badge\",\"text\":\"PID " << pid << "\",\"bg\":\"surfaceAlt\",\"color\":\"info\"},"
      << "{\"type\":\"button\",\"label\":\"心跳 +1\",\"action\":\"ping\",\"variant\":\"primary\"}"
      << "]},"
      << "{\"type\":\"canvas\",\"viewWidth\":360,\"viewHeight\":112,\"height\":112,\"radius\":10,\"primitives\":["
      << "{\"type\":\"roundRect\",\"x\":0,\"y\":0,\"w\":360,\"h\":112,\"r\":10,\"fill\":{\"type\":\"linear\",\"x1\":0,\"y1\":0,\"x2\":1,\"y2\":1,\"stops\":[{\"offset\":0,\"color\":\"rgba(30,58,138,0.45)\"},{\"offset\":1,\"color\":\"rgba(15,23,42,0.75)\"}]},\"stroke\":\"border\",\"strokeWidth\":1},"
      << "{\"type\":\"image\",\"src\":\"badge.png\",\"x\":14,\"y\":16,\"w\":42,\"h\":42,\"radius\":10,\"action\":\"canvas_tap\"},"
      << "{\"type\":\"circle\",\"cx\":35,\"cy\":37,\"r\":24,\"stroke\":\"rgba(96,165,250,0.45)\",\"strokeWidth\":1.5},"
      << "{\"type\":\"arc\",\"cx\":35,\"cy\":37,\"r\":24,\"startAngle\":0,\"sweepAngle\":" << (sweep < 6.0 ? 6.0 : sweep) << ",\"stroke\":\"accent\",\"strokeWidth\":3},"
      << "{\"type\":\"text\",\"x\":70,\"y\":32,\"text\":\"" << ep << " 实时画布\",\"size\":10,\"bold\":true,\"color\":\"fg\"},"
      << "{\"type\":\"text\",\"x\":70,\"y\":50,\"text\":\"刷新 " << refreshCount << " · 动作 " << actionCount << " · 密钥 " << (hasSecret ? "已配置" : "未配置") << "\",\"size\":8.5,\"color\":\"muted\"},"
      << "{\"type\":\"line\",\"x1\":70,\"y1\":62,\"x2\":255,\"y2\":62,\"stroke\":\"border\",\"strokeWidth\":1},"
      << "{\"type\":\"path\",\"d\":\"M 72 86 L 94 86 L 106 70 L 118 98 L 130 78 L 142 86 Q 160 68 178 86 L 240 86\",\"stroke\":\"success\",\"strokeWidth\":2.2},"
      << "{\"type\":\"polyline\",\"points\":[[16,92],[28,84],[40,94],[54,78]],\"stroke\":\"info\",\"strokeWidth\":1.8},"
      << "{\"type\":\"group\",\"tx\":272,\"ty\":16,\"children\":["
      << "{\"type\":\"roundRect\",\"x\":0,\"y\":0,\"w\":74,\"h\":80,\"r\":10,\"fill\":{\"type\":\"radial\",\"cx\":0.5,\"cy\":0.4,\"r\":0.7,\"stops\":[{\"offset\":0,\"color\":\"rgba(96,165,250,0.55)\"},{\"offset\":1,\"color\":\"rgba(59,130,246,0.18)\"}]},\"stroke\":\"accent\",\"strokeWidth\":1.2,\"action\":\"canvas_tap\"},"
      << "{\"type\":\"ellipse\",\"cx\":37,\"cy\":28,\"rx\":16,\"ry\":12,\"fill\":\"rgba(255,255,255,0.14)\"},"
      << "{\"type\":\"icon\",\"name\":\"bolt\",\"x\":28,\"y\":19,\"size\":18,\"color\":\"warning\"},"
      << "{\"type\":\"text\",\"x\":37,\"y\":58,\"text\":\"点我触发\",\"size\":8.5,\"bold\":true,\"color\":\"fg\",\"align\":\"center\"},"
      << "{\"type\":\"text\",\"x\":37,\"y\":72,\"text\":\"#" << actionCount << "\",\"size\":8,\"color\":\"accent\",\"align\":\"center\"}"
      << "]}"
      << "]}"
      << "]}";
    return u.str();
}

} // namespace

int main()
{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    int refreshCount = 0;
    int actionCount = 0;
    std::string prefix = "心跳";
    bool hasSecret = false;
    const unsigned long pid = currentPid();

    auto applySettingsFromLine = [&](const std::string &line) {
        const std::string p = extractJsonString(line, "prefix");
        if (!p.empty())
            prefix = p;
        const std::string sec = extractJsonString(line, "api_secret");
        hasSecret = !sec.empty();
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty())
            continue;

        const std::string type = extractJsonString(line, "type");
        const int id = extractJsonInt(line, "id");

        if (type == "initialize") {
            applySettingsFromLine(line);
            std::ostringstream oss;
            oss << "{\"type\":\"initialized\",\"id\":" << id
                << ",\"ok\":true,\"capabilities\":[\"refresh\",\"action\",\"settings\",\"ui\"]}";
            writeLine(oss.str());
        } else if (type == "settings_updated") {
            applySettingsFromLine(line);
        } else if (type == "refresh") {
            ++refreshCount;
            const std::tm t = nowLocalTm();
            const std::string ts = formatDateTime(t);
            const std::string ui = buildDualLayerUiJson(
                prefix, formatTime(t), t.tm_sec, refreshCount, actionCount, hasSecret, pid);
            std::ostringstream oss;
            oss << "{\"type\":\"publish\",\"id\":" << id
                << ",\"title\":\"本地时钟心跳（D2 示例）\""
                << ",\"summary\":\"[" << escapeJson(prefix) << "] 时间=" << ts
                << " · 刷新=" << refreshCount
                << " · 动作=" << actionCount
                << " · 密钥=" << (hasSecret ? "已配置" : "未配置")
                << " · PID=" << pid << "\""
                << ",\"data\":{\"prefix\":\"" << escapeJson(prefix)
                << "\",\"time\":\"" << ts
                << "\",\"refreshCount\":" << refreshCount
                << ",\"actionCount\":" << actionCount
                << ",\"hasSecret\":" << (hasSecret ? "true" : "false")
                << ",\"pid\":" << pid << "}"
                << ",\"capsuleSlot\":\"" << escapeJson(prefix) << " #" << actionCount << "\""
                << ",\"ui\":" << ui << "}";
            writeLine(oss.str());
        } else if (type == "action") {
            const std::string actionId = extractJsonString(line, "actionId");
            if (actionId == "simulate_hang") {
                std::this_thread::sleep_for(std::chrono::seconds(60));
                continue;
            }
            if (actionId == "simulate_crash") {
                return 42;
            }
            ++actionCount;
            const std::tm t = nowLocalTm();
            const std::string ts = formatDateTime(t);
            const std::string act = actionId.empty() ? "ping" : actionId;
            const std::string ui = buildDualLayerUiJson(
                prefix, formatTime(t), t.tm_sec, refreshCount, actionCount, hasSecret, pid);
            std::ostringstream oss;
            oss << "{\"type\":\"publish\",\"id\":" << id
                << ",\"title\":\"本地时钟心跳（D2 示例）\""
                << ",\"summary\":\"[" << escapeJson(prefix) << "] 已响应动作("
                << escapeJson(act)
                << ") · 时间=" << ts
                << " · 动作=" << actionCount
                << " · 密钥=" << (hasSecret ? "已配置" : "未配置")
                << " · PID=" << pid << "\""
                << ",\"data\":{\"prefix\":\"" << escapeJson(prefix)
                << "\",\"lastAction\":\"" << escapeJson(act)
                << "\",\"time\":\"" << ts
                << "\",\"refreshCount\":" << refreshCount
                << ",\"actionCount\":" << actionCount
                << ",\"hasSecret\":" << (hasSecret ? "true" : "false")
                << ",\"pid\":" << pid << "}"
                << ",\"capsuleToast\":\"动作 " << escapeJson(act) << " 已响应 (#" << actionCount << ")\""
                << ",\"capsuleToastDurationMs\":3500"
                << ",\"capsuleSlot\":\"" << escapeJson(prefix) << " #" << actionCount << "\""
                << ",\"ui\":" << ui << "}";
            writeLine(oss.str());
        } else if (type == "shutdown") {
            std::ostringstream oss;
            oss << "{\"type\":\"shutdown_ack\",\"id\":" << id << "}";
            writeLine(oss.str());
            break;
        }
    }
    return 0;
}
