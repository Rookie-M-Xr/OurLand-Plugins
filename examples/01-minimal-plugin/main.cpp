/**
 * @file main.cpp
 * @brief 示例 01：最小插件（加载握手 -> 响应刷新 -> 优雅卸载）
 *
 * 设计要点：
 * 1. 插件作为独立进程运行，不链接 Qt，也不包含任何 OurLand 内部头文件；
 * 2. 宿主通过 stdin 发送 UTF-8 JSON Lines，插件通过 stdout 返回响应；
 * 3. 所有诊断日志必须输出到 stderr，禁止向 stdout 打印非 JSON 内容。
 */

#include <ourland_plugin/plugin_sdk.hpp>

#include <sstream>
#include <string>

class MinimalPlugin final : public ourland::PluginBase {
public:
    bool onInitialize(const ourland::InitContext &ctx, std::string &errorMessage) override
    {
        (void)errorMessage;
        m_hostVersion = ctx.hostVersion;
        m_pluginId    = ctx.pluginId;
        return true;
    }

    void onRefresh(const ourland::RefreshRequest &req, ourland::HostChannel &host) override
    {
        ++m_refreshCount;

        ourland::PublishPayload payload;
        payload.title   = "最小插件运行正常";
        payload.summary = "已响应刷新 #" + std::to_string(m_refreshCount)
                        + "（宿主版本 " + (m_hostVersion.empty() ? "unknown" : m_hostVersion) + "）";

        std::ostringstream data;
        data << "{\"pluginId\":" << ourland::json::quote(m_pluginId)
             << ",\"refreshCount\":" << m_refreshCount
             << ",\"pid\":" << ourland::currentProcessId()
             << ",\"reason\":" << ourland::json::quote(req.reason) << "}";
        payload.dataJson = data.str();

        payload.uiJson = R"({"version":1,"root":{"type":"col","gap":8,"children":[)"
                         R"({"type":"text","text":"Hello from OurLand Minimal Plugin","weight":"bold"},)"
                         R"({"type":"text","text":)" + ourland::json::quote(payload.summary) + R"(,"color":"muted"}]}})";

        host.publish(req.requestId, payload);
    }

    void onShutdown() override
    {
        // 最小插件无额外句柄或线程需要释放；实际插件应在此处落盘并回收资源
    }

private:
    std::string m_hostVersion;
    std::string m_pluginId;
    int         m_refreshCount = 0;
};

int main()
{
    MinimalPlugin plugin;
    return ourland::runPlugin(plugin);
}
