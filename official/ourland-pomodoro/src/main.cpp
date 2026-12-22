/**
 * @file main.cpp
 * @brief OurLand 官方番茄钟独立进程插件（D2，零 Qt 依赖，纯 C++17 + 公开 SDK）。
 *
 * 通信协议：stdin / stdout UTF-8 JSON Lines（单行 <= 64 KiB）
 * - 接收宿主命令：initialize / refresh / action / settings_updated / shutdown
 * - 推送宿主载荷：publish（含声明式双层 UI、capsuleSlot、capsuleToast、keepAlive、contextActions）
 */

#include "ourland_plugin/plugin_sdk.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace {

enum class PomodoroPhase {
    Ready,
    Running,
    Paused,
    Done
};

constexpr int kMinMinutes = 1;
constexpr int kMaxMinutes = 120;
constexpr int kDefaultMinutes = 25;

struct PomodoroState {
    PomodoroPhase phase = PomodoroPhase::Ready;
    int focusMinutes = kDefaultMinutes;
    int64_t totalMs = int64_t(kDefaultMinutes) * 60 * 1000;
    int64_t remainMs = int64_t(kDefaultMinutes) * 60 * 1000;
    std::chrono::steady_clock::time_point lastTick{};
    int completedCount = 0;
    int lastPublishedSec = -1;
};

std::mutex g_stateMutex;
std::mutex g_ioMutex;
std::condition_variable g_cv;
std::atomic<bool> g_exiting{false};
PomodoroState g_state;

int clampMinutes(int minutes)
{
    return std::max(kMinMinutes, std::min(kMaxMinutes, minutes));
}

int parseFocusMinutesFromJson(const std::string &settingsRaw, int fallback)
{
    const std::size_t pos = ourland::json::findKeyValueStart(settingsRaw, "focusMinutes");
    if (pos == std::string::npos || pos >= settingsRaw.size())
        return clampMinutes(fallback);
    const char *start = settingsRaw.c_str() + pos;
    char *end = nullptr;
    const double val = std::strtod(start, &end);
    if (end == start || !std::isfinite(val))
        return clampMinutes(fallback);
    return clampMinutes(static_cast<int>(std::llround(val)));
}

std::string formatMmSs(int64_t remainMs)
{
    const int totalSec = std::max(0, static_cast<int>((remainMs + 999) / 1000));
    const int mm = totalSec / 60;
    const int ss = totalSec % 60;
    char buf[32] = {};
    std::snprintf(buf, sizeof(buf), "%02d:%02d", mm, ss);
    return std::string(buf);
}

void writeJsonLineLocked(const std::string &line)
{
    if (line.size() + 1 > OURLAND_MAX_MESSAGE_BYTES)
        return;
    std::lock_guard<std::mutex> ioLock(g_ioMutex);
    std::cout << line << '\n' << std::flush;
}

std::string phaseLabel(PomodoroPhase p)
{
    switch (p) {
    case PomodoroPhase::Ready:   return "准备就绪";
    case PomodoroPhase::Running: return "专注中";
    case PomodoroPhase::Paused:  return "已暂停";
    case PomodoroPhase::Done:    return "专注完成";
    }
    return "准备就绪";
}

std::string phaseAccentColor(PomodoroPhase p)
{
    switch (p) {
    case PomodoroPhase::Ready:   return "#3B82F6";
    case PomodoroPhase::Running: return "#EF4444";
    case PomodoroPhase::Paused:  return "#F59E0B";
    case PomodoroPhase::Done:    return "#10B981";
    }
    return "#3B82F6";
}

std::string buildUiJson(const PomodoroState &st)
{
    const std::string timeStr = formatMmSs(st.remainMs);
    const std::string pLabel = phaseLabel(st.phase);
    const std::string accent = phaseAccentColor(st.phase);
    const double progress = (st.totalMs > 0)
        ? std::max(0.0, std::min(1.0, 1.0 - (double(st.remainMs) / double(st.totalMs))))
        : 0.0;
    const int pct = static_cast<int>(std::llround(progress * 100.0));
    const double sweep = (st.phase == PomodoroPhase::Done)
        ? 360.0
        : std::max(4.0, progress * 360.0);

    std::ostringstream u;
    u << "{"
      << "\"type\":\"col\",\"bg\":\"surface\",\"border\":\"border\",\"radius\":12,\"padding\":12,\"gap\":10,\"children\":["
      << "{\"type\":\"row\",\"gap\":8,\"children\":["
      << "{\"type\":\"icon\",\"name\":\"clock\",\"size\":16,\"color\":\"" << accent << "\"},"
      << "{\"type\":\"text\",\"text\":\"番茄钟\",\"size\":11,\"bold\":true,\"color\":\"fg\",\"flex\":1},"
      << "{\"type\":\"badge\",\"text\":\"" << pLabel << "\",\"bg\":\"surfaceAlt\",\"color\":\"" << accent << "\"}"
      << "]},"
      << "{\"type\":\"canvas\",\"viewWidth\":356,\"viewHeight\":116,\"height\":116,\"radius\":10,\"primitives\":["
      << "{\"type\":\"roundRect\",\"x\":0,\"y\":0,\"w\":356,\"h\":116,\"r\":10,"
      << "\"fill\":{\"type\":\"linear\",\"x1\":0,\"y1\":0,\"x2\":1,\"y2\":1,"
      << "\"stops\":[{\"offset\":0,\"color\":\"rgba(30,41,59,0.55)\"},{\"offset\":1,\"color\":\"rgba(15,23,42,0.82)\"}]},"
      << "\"stroke\":\"border\",\"strokeWidth\":1},"
      << "{\"type\":\"circle\",\"cx\":64,\"cy\":58,\"r\":42,\"fill\":\"rgba(255,255,255,0.04)\","
      << "\"stroke\":\"rgba(148,163,184,0.22)\",\"strokeWidth\":5,\"action\":\"toggle\"},"
      << "{\"type\":\"arc\",\"cx\":64,\"cy\":58,\"r\":42,\"startAngle\":0,\"sweepAngle\":" << sweep
      << ",\"stroke\":\"" << accent << "\",\"strokeWidth\":5},"
      << "{\"type\":\"text\",\"x\":64,\"y\":56,\"text\":\"" << timeStr
      << "\",\"size\":15,\"bold\":true,\"color\":\"fg\",\"align\":\"center\",\"action\":\"toggle\"},"
      << "{\"type\":\"text\",\"x\":64,\"y\":75,\"text\":\"" << pLabel
      << "\",\"size\":8,\"color\":\"muted\",\"align\":\"center\",\"action\":\"toggle\"},"
      << "{\"type\":\"text\",\"x\":126,\"y\":36,\"text\":\"专注时长 " << st.focusMinutes << " 分钟\",\"size\":10.5,\"bold\":true,\"color\":\"fg\"},"
      << "{\"type\":\"text\",\"x\":126,\"y\":58,\"text\":\"当前进度 " << pct << "% · 本次完成 " << st.completedCount << " 轮\",\"size\":8.8,\"color\":\"muted\"},"
      << "{\"type\":\"line\",\"x1\":126,\"y1\":72,\"x2\":336,\"y2\":72,\"stroke\":\"border\",\"strokeWidth\":1},"
      << "{\"type\":\"text\",\"x\":126,\"y\":92,\"text\":\""
      << (st.phase == PomodoroPhase::Running
              ? "点击左侧圆环或下方按钮可随时暂停"
              : (st.phase == PomodoroPhase::Paused
                     ? "倒计时已暂停，随时可继续或结束"
                     : (st.phase == PomodoroPhase::Done
                            ? "本轮专注已达成，休息一下再开始吧"
                            : "点击「开始专注」启动独立进程倒计时")))
      << "\",\"size\":8.2,\"color\":\"muted\"}"
      << "]},"
      << "{\"type\":\"row\",\"gap\":8,\"children\":[";

    if (st.phase == PomodoroPhase::Running) {
        u << "{\"type\":\"button\",\"label\":\"暂停\",\"action\":\"pause\",\"variant\":\"primary\"},"
          << "{\"type\":\"button\",\"label\":\"结束\",\"action\":\"finish\",\"variant\":\"danger\"}";
    } else if (st.phase == PomodoroPhase::Paused) {
        u << "{\"type\":\"button\",\"label\":\"继续专注\",\"action\":\"resume\",\"variant\":\"primary\"},"
          << "{\"type\":\"button\",\"label\":\"结束\",\"action\":\"finish\",\"variant\":\"danger\"}";
    } else {
        u << "{\"type\":\"button\",\"label\":\""
          << (st.phase == PomodoroPhase::Done ? "再来一轮" : "开始专注")
          << "\",\"action\":\"start\",\"variant\":\"primary\"},"
          << "{\"type\":\"button\",\"label\":\"-5 分\",\"action\":\"sub5\"},"
          << "{\"type\":\"button\",\"label\":\"+5 分\",\"action\":\"add5\"}";
    }

    u << "]}"
      << "]}";
    return u.str();
}

std::string buildContextActionsJson(PomodoroPhase phase)
{
    if (phase == PomodoroPhase::Running) {
        return "[{\"id\":\"pause\",\"label\":\"暂停专注\"},"
               "{\"id\":\"finish\",\"label\":\"结束专注\"},"
               "{\"id\":\"open\",\"label\":\"打开番茄钟\"}]";
    }
    if (phase == PomodoroPhase::Paused) {
        return "[{\"id\":\"resume\",\"label\":\"继续专注\"},"
               "{\"id\":\"finish\",\"label\":\"结束专注\"},"
               "{\"id\":\"open\",\"label\":\"打开番茄钟\"}]";
    }
    return "[{\"id\":\"start\",\"label\":\"开始专注\"},"
           "{\"id\":\"open\",\"label\":\"打开番茄钟\"}]";
}

std::string buildPublishJson(int64_t reqId, const PomodoroState &st, const std::string &toast = {})
{
    const std::string timeStr = formatMmSs(st.remainMs);
    const bool keepAlive = (st.phase == PomodoroPhase::Running || st.phase == PomodoroPhase::Paused);

    std::string capsuleSlot;
    std::string capsuleSlotColor;
    if (st.phase == PomodoroPhase::Running) {
        capsuleSlot = "专注 " + timeStr;
        capsuleSlotColor = "#EF4444";
    } else if (st.phase == PomodoroPhase::Paused) {
        capsuleSlot = "暂停 " + timeStr;
        capsuleSlotColor = "#F59E0B";
    }

    std::ostringstream oss;
    oss << "{\"type\":\"publish\",\"id\":" << reqId
        << ",\"title\":\"番茄钟\""
        << ",\"summary\":" << ourland::json::quote(phaseLabel(st.phase) + " · " + timeStr)
        << ",\"keepAlive\":" << (keepAlive ? "true" : "false")
        << ",\"data\":{"
        << "\"phase\":" << ourland::json::quote(phaseLabel(st.phase))
        << ",\"focusMinutes\":" << st.focusMinutes
        << ",\"remainMs\":" << st.remainMs
        << ",\"totalMs\":" << st.totalMs
        << ",\"completedCount\":" << st.completedCount
        << ",\"pid\":" << ourland::currentProcessId()
        << "}"
        << ",\"capsuleSlot\":" << ourland::json::quote(capsuleSlot)
        << ",\"capsuleSlotColor\":" << ourland::json::quote(capsuleSlotColor)
        << ",\"contextActions\":" << buildContextActionsJson(st.phase);

    if (!toast.empty()) {
        oss << ",\"capsuleToast\":" << ourland::json::quote(toast)
            << ",\"capsuleToastDurationMs\":6000";
    }

    oss << ",\"ui\":" << buildUiJson(st) << "}";
    return oss.str();
}

void tickerLoop()
{
    std::unique_lock<std::mutex> lock(g_stateMutex);
    while (!g_exiting.load()) {
        if (g_state.phase != PomodoroPhase::Running) {
            g_cv.wait(lock, []() {
                return g_exiting.load() || g_state.phase == PomodoroPhase::Running;
            });
            continue;
        }

        g_cv.wait_for(lock, std::chrono::milliseconds(200), []() {
            return g_exiting.load() || g_state.phase != PomodoroPhase::Running;
        });
        if (g_exiting.load() || g_state.phase != PomodoroPhase::Running)
            continue;

        const auto now = std::chrono::steady_clock::now();
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   now - g_state.lastTick)
                                   .count();
        if (elapsedMs <= 0)
            continue;

        g_state.lastTick = now;
        g_state.remainMs = std::max<int64_t>(0, g_state.remainMs - elapsedMs);

        if (g_state.remainMs <= 0) {
            g_state.phase = PomodoroPhase::Done;
            g_state.remainMs = 0;
            g_state.completedCount += 1;
            g_state.lastPublishedSec = 0;
            const std::string toast = "专注完成！已专注 " + std::to_string(g_state.focusMinutes) + " 分钟";
            const std::string msg = buildPublishJson(0, g_state, toast);
            lock.unlock();
            writeJsonLineLocked(msg);
            lock.lock();
            continue;
        }

        const int curSec = static_cast<int>((g_state.remainMs + 999) / 1000);
        if (curSec != g_state.lastPublishedSec) {
            g_state.lastPublishedSec = curSec;
            const std::string msg = buildPublishJson(0, g_state);
            lock.unlock();
            writeJsonLineLocked(msg);
            lock.lock();
        }
    }
}

void applyActionLocked(const std::string &actionId, std::string *toastOut)
{
    const auto now = std::chrono::steady_clock::now();
    if (actionId == "start") {
        if (g_state.phase == PomodoroPhase::Paused) {
            g_state.phase = PomodoroPhase::Running;
            g_state.lastTick = now;
        } else {
            g_state.totalMs = int64_t(g_state.focusMinutes) * 60 * 1000;
            g_state.remainMs = g_state.totalMs;
            g_state.phase = PomodoroPhase::Running;
            g_state.lastTick = now;
        }
        g_state.lastPublishedSec = static_cast<int>((g_state.remainMs + 999) / 1000);
    } else if (actionId == "pause") {
        if (g_state.phase == PomodoroPhase::Running) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     now - g_state.lastTick)
                                     .count();
            g_state.remainMs = std::max<int64_t>(0, g_state.remainMs - std::max<int64_t>(0, elapsed));
            g_state.phase = PomodoroPhase::Paused;
            g_state.lastPublishedSec = static_cast<int>((g_state.remainMs + 999) / 1000);
        }
    } else if (actionId == "resume") {
        if (g_state.phase == PomodoroPhase::Paused) {
            g_state.phase = PomodoroPhase::Running;
            g_state.lastTick = now;
            g_state.lastPublishedSec = static_cast<int>((g_state.remainMs + 999) / 1000);
        }
    } else if (actionId == "toggle") {
        if (g_state.phase == PomodoroPhase::Running) {
            applyActionLocked("pause", toastOut);
        } else if (g_state.phase == PomodoroPhase::Paused) {
            applyActionLocked("resume", toastOut);
        } else {
            applyActionLocked("start", toastOut);
        }
    } else if (actionId == "finish" || actionId == "stop" || actionId == "reset") {
        const bool wasActive = (g_state.phase == PomodoroPhase::Running || g_state.phase == PomodoroPhase::Paused);
        g_state.phase = PomodoroPhase::Ready;
        g_state.totalMs = int64_t(g_state.focusMinutes) * 60 * 1000;
        g_state.remainMs = g_state.totalMs;
        g_state.lastPublishedSec = static_cast<int>((g_state.remainMs + 999) / 1000);
        if (wasActive && actionId == "finish" && toastOut)
            *toastOut = "已结束本轮专注";
    } else if (actionId == "add5") {
        if (g_state.phase == PomodoroPhase::Ready || g_state.phase == PomodoroPhase::Done) {
            g_state.focusMinutes = clampMinutes(g_state.focusMinutes + 5);
            g_state.totalMs = int64_t(g_state.focusMinutes) * 60 * 1000;
            g_state.remainMs = g_state.totalMs;
            g_state.phase = PomodoroPhase::Ready;
        }
    } else if (actionId == "sub5") {
        if (g_state.phase == PomodoroPhase::Ready || g_state.phase == PomodoroPhase::Done) {
            g_state.focusMinutes = clampMinutes(g_state.focusMinutes - 5);
            g_state.totalMs = int64_t(g_state.focusMinutes) * 60 * 1000;
            g_state.remainMs = g_state.totalMs;
            g_state.phase = PomodoroPhase::Ready;
        }
    }
}

} // namespace

int main()
{
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::ios::sync_with_stdio(false);

    std::thread ticker(tickerLoop);

    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty())
            continue;
        if (line.size() > OURLAND_MAX_MESSAGE_BYTES)
            continue;

        const std::string type = ourland::json::getString(line, "type");
        const int64_t reqId = ourland::json::getInt(line, "id", 0);

        if (type == "initialize") {
            const int hostApi = static_cast<int>(ourland::json::getInt(line, "apiVersion", 1));
            const std::string settingsRaw = ourland::json::getObjectRaw(line, "settings", "{}");
            if (hostApi != OURLAND_PROTOCOL_API_VERSION) {
                std::ostringstream err;
                err << "{\"type\":\"initialized\",\"id\":" << reqId
                    << ",\"ok\":false,\"message\":\"不支持的宿主 API 版本\"}";
                writeJsonLineLocked(err.str());
                break;
            }
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                g_state.focusMinutes = parseFocusMinutesFromJson(settingsRaw, kDefaultMinutes);
                g_state.totalMs = int64_t(g_state.focusMinutes) * 60 * 1000;
                g_state.remainMs = g_state.totalMs;
                g_state.phase = PomodoroPhase::Ready;
            }
            std::ostringstream ack;
            ack << "{\"type\":\"initialized\",\"id\":" << reqId
                << ",\"ok\":true,\"abiVersion\":\"" << OURLAND_PLUGIN_ABI_VERSION_STR << "\"}";
            writeJsonLineLocked(ack.str());
        } else if (type == "settings_updated") {
            const std::string settingsRaw = ourland::json::getObjectRaw(line, "settings", "{}");
            std::string publishMsg;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                g_state.focusMinutes = parseFocusMinutesFromJson(settingsRaw, g_state.focusMinutes);
                if (g_state.phase == PomodoroPhase::Ready || g_state.phase == PomodoroPhase::Done) {
                    g_state.totalMs = int64_t(g_state.focusMinutes) * 60 * 1000;
                    g_state.remainMs = g_state.totalMs;
                }
                publishMsg = buildPublishJson(0, g_state);
            }
            writeJsonLineLocked(publishMsg);
        } else if (type == "refresh") {
            std::string publishMsg;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                if (g_state.phase == PomodoroPhase::Running) {
                    const auto now = std::chrono::steady_clock::now();
                    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                             now - g_state.lastTick)
                                             .count();
                    if (elapsed > 0) {
                        g_state.lastTick = now;
                        g_state.remainMs = std::max<int64_t>(0, g_state.remainMs - elapsed);
                    }
                }
                publishMsg = buildPublishJson(reqId, g_state);
            }
            writeJsonLineLocked(publishMsg);
        } else if (type == "action") {
            const std::string actionId = ourland::json::getString(line, "actionId");
            std::string publishMsg;
            {
                std::lock_guard<std::mutex> lock(g_stateMutex);
                std::string toast;
                applyActionLocked(actionId, &toast);
                publishMsg = buildPublishJson(reqId, g_state, toast);
            }
            g_cv.notify_all();
            writeJsonLineLocked(publishMsg);
        } else if (type == "shutdown") {
            std::ostringstream ack;
            ack << "{\"type\":\"shutdown_ack\",\"id\":" << reqId << "}";
            writeJsonLineLocked(ack.str());
            break;
        }
    }

    g_exiting.store(true);
    g_cv.notify_all();
    if (ticker.joinable())
        ticker.join();
    return 0;
}
