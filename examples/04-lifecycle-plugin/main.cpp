/**
 * @file main.cpp
 * @brief 示例 04：生命周期插件（启动、后台线程、停止与资源释放）
 *
 * 重点演示：
 * 1. onInitialize 阶段再启动后台工作线程（避免在全局静态构造器中起线程）；
 * 2. 后台线程严禁直接写 stdout（统一由主线程在 onRefresh 中序列化输出，保证线程安全）；
 * 3. onShutdown 具备幂等性（可能被 shutdown 消息和 EOF 兜底先后触发），
 *    通过条件变量立即唤醒并 join 后台线程，确保在宿主 1500 ms 宽限期内干净退出。
 */

#include <ourland_plugin/plugin_sdk.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

class LifecyclePlugin final : public ourland::PluginBase {
public:
    ~LifecyclePlugin() override
    {
        stopWorker();
    }

    bool onInitialize(const ourland::InitContext &ctx, std::string &errorMessage) override
    {
        (void)ctx;
        (void)errorMessage;
        startWorker();
        return true;
    }

    void onRefresh(const ourland::RefreshRequest &req, ourland::HostChannel &host) override
    {
        uint64_t ticks = 0;
        {
            std::lock_guard<std::mutex> lk(m_mu);
            ticks = m_tickCount;
        }

        ourland::PublishPayload p;
        p.title   = "生命周期监控示例";
        p.summary = "后台采样计数：" + std::to_string(ticks) + " 次（PID "
                  + std::to_string(ourland::currentProcessId()) + "）";

        std::ostringstream data;
        data << "{\"ticks\":" << ticks
             << ",\"workerRunning\":" << (m_running.load() ? "true" : "false") << "}";
        p.dataJson = data.str();
        p.uiJson = R"({"version":1,"root":{"type":"col","gap":6,"children":[)"
                   R"({"type":"text","text":"后台工作线程运行中","weight":"bold"},)"
                   R"({"type":"text","text":)" + ourland::json::quote(p.summary) + R"(,"color":"muted"}]}})";

        host.publish(req.requestId, p);
    }

    void onShutdown() override
    {
        stopWorker();
    }

private:
    void startWorker()
    {
        if (m_running.exchange(true))
            return;
        m_worker = std::thread([this]() {
            std::unique_lock<std::mutex> lk(m_mu);
            while (m_running.load()) {
                if (m_cv.wait_for(lk, std::chrono::milliseconds(500),
                                  [this]() { return !m_running.load(); })) {
                    break;
                }
                ++m_tickCount;
            }
        });
    }

    void stopWorker()
    {
        if (!m_running.exchange(false))
            return;
        m_cv.notify_all();
        if (m_worker.joinable()) {
            m_worker.join();
        }
    }

    std::atomic<bool>       m_running{false};
    std::mutex              m_mu;
    std::condition_variable m_cv;
    uint64_t                m_tickCount = 0;
    std::thread             m_worker;
};

int main()
{
    LifecyclePlugin plugin;
    return ourland::runPlugin(plugin);
}
