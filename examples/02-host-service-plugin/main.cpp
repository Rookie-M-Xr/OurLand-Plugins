/**
 * @file main.cpp
 * @brief 示例 02：接口调用插件（调用宿主提供的 ABI 服务）
 *
 * 演示如何通过公共协议调用宿主服务：
 * 1. 读取 initialize / settings_updated 下发的配置项（含 secret 凭据存在性检测，绝不打印明文）；
 * 2. 向宿主发送胶囊临时提醒（capsuleToast + capsuleToastDurationMs）；
 * 3. 更新灵动岛胶囊常驻位（capsuleSlot + capsuleSlotColor）。
 */

#include <ourland_plugin/plugin_sdk.hpp>

#include <sstream>
#include <string>

class HostServicePlugin final : public ourland::PluginBase {
public:
    OurLandAbiRequirement abiRequirement() const override
    {
        OurLandAbiRequirement req{};
        req.struct_size        = sizeof(OurLandAbiRequirement);
        req.abi_major          = OURLAND_PLUGIN_ABI_MAJOR;
        req.min_abi_minor      = 0u;
        req.max_abi_minor      = 0u;
        req.required_caps_mask = OURLAND_CAP_D2_JSONLINES
                               | OURLAND_CAP_CAPSULE_TOAST
                               | OURLAND_CAP_CAPSULE_SLOT
                               | OURLAND_CAP_SETTINGS_SECRETS;
        return req;
    }

    bool onInitialize(const ourland::InitContext &ctx, std::string &errorMessage) override
    {
        (void)errorMessage;
        applySettings(ctx.settingsJson);
        return true;
    }

    void onSettingsUpdated(const std::string &settingsJson, ourland::HostChannel &host) override
    {
        applySettings(settingsJson);
        host.logStderr("[host-service] settings updated (secret configured="
                       + std::string(m_hasSecret ? "true" : "false") + ")");
    }

    void onRefresh(const ourland::RefreshRequest &req, ourland::HostChannel &host) override
    {
        ourland::PublishPayload p;
        p.title   = "宿主服务调用示例";
        p.summary = "常驻位：" + m_slotLabel + " · 凭据：" + (m_hasSecret ? "已配置" : "未配置");

        p.capsuleToast           = "宿主服务示例已刷新：" + m_slotLabel;
        p.capsuleToastDurationMs = 3000;
        p.capsuleSlot            = m_slotLabel;
        p.capsuleSlotColor       = m_slotColor;

        std::ostringstream data;
        data << "{\"slotLabel\":" << ourland::json::quote(m_slotLabel)
             << ",\"slotColor\":" << ourland::json::quote(m_slotColor)
             << ",\"secretConfigured\":" << (m_hasSecret ? "true" : "false") << "}";
        p.dataJson = data.str();

        host.publish(req.requestId, p);
    }

private:
    void applySettings(const std::string &settingsJson)
    {
        const std::string label = ourland::json::getString(settingsJson, "slotLabel", "SDK OK");
        const std::string color = ourland::json::getString(settingsJson, "slotColor", "#38bdf8");
        const std::string token = ourland::json::getString(settingsJson, "apiToken", "");
        m_slotLabel = label.empty() ? "SDK OK" : label;
        m_slotColor = color.empty() ? "#38bdf8" : color;
        // 注意：绝不把 token 明文写入日志或返回给 data/ui！
        m_hasSecret = !token.empty();
    }

    std::string m_slotLabel = "SDK OK";
    std::string m_slotColor = "#38bdf8";
    bool        m_hasSecret = false;
};

int main()
{
    HostServicePlugin plugin;
    return ourland::runPlugin(plugin);
}
