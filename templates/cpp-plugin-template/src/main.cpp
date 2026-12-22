/**
 * @file src/main.cpp
 * @brief OurLand C++17 D2 插件新工程模板入口
 */

#include <ourland_plugin/plugin_sdk.hpp>

#include <string>

class MyPlugin final : public ourland::PluginBase {
public:
    bool onInitialize(const ourland::InitContext &ctx, std::string &errorMessage) override
    {
        (void)errorMessage;
        m_hostVersion = ctx.hostVersion;
        return true;
    }

    void onRefresh(const ourland::RefreshRequest &req, ourland::HostChannel &host) override
    {
        ourland::PublishPayload payload;
        payload.title    = "我的第一个 OurLand 插件";
        payload.summary  = "已连接 OurLand " + (m_hostVersion.empty() ? "host" : m_hostVersion);
        payload.dataJson = "{\"status\":\"ok\"}";
        payload.uiJson   = R"({"version":1,"root":{"type":"col","gap":8,"children":[)"
                           R"({"type":"text","text":"模板插件运行成功！","weight":"bold"},)"
                           R"({"type":"text","text":"修改 src/main.cpp 开始构建你的扩展功能。","color":"muted"}]}})";
        host.publish(req.requestId, payload);
    }

    void onShutdown() override
    {
        // 在此释放线程、句柄、文件锁等资源
    }

private:
    std::string m_hostVersion;
};

int main()
{
    MyPlugin plugin;
    return ourland::runPlugin(plugin);
}
