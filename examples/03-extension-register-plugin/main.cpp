/**
 * @file main.cpp
 * @brief 示例 03：功能注册插件（注册 UI 扩展、声明式 Canvas 与交互动作）
 *
 * 架构说明：
 * 插件不直接创建 Qt QWidget（避免跨模块 Qt ABI 与主线程阻塞风险），
 * 而是通过 publish.ui 向宿主注册声明式组件树与 2D Canvas 图元，
 * 并通过 action 消息接收用户在按钮上的点击回调。
 */

#include <ourland_plugin/plugin_sdk.hpp>

#include <algorithm>
#include <sstream>
#include <string>

class ExtensionRegisterPlugin final : public ourland::PluginBase {
public:
    OurLandAbiRequirement abiRequirement() const override
    {
        OurLandAbiRequirement req{};
        req.struct_size        = sizeof(OurLandAbiRequirement);
        req.abi_major          = OURLAND_PLUGIN_ABI_MAJOR;
        req.min_abi_minor      = 0u;
        req.max_abi_minor      = 0u;
        req.required_caps_mask = OURLAND_CAP_D2_JSONLINES
                               | OURLAND_CAP_UI_SCHEMA_V1
                               | OURLAND_CAP_UI_CANVAS_V1;
        return req;
    }

    void onRefresh(const ourland::RefreshRequest &req, ourland::HostChannel &host) override
    {
        publishView(req.requestId, host, "");
    }

    void onAction(const ourland::ActionRequest &req, ourland::HostChannel &host) override
    {
        if (req.actionId == "inc") {
            m_progress = std::min(100, m_progress + 10);
            publishView(req.requestId, host, "进度 +10% -> " + std::to_string(m_progress) + "%");
        } else if (req.actionId == "dec") {
            m_progress = std::max(0, m_progress - 10);
            publishView(req.requestId, host, "进度 -10% -> " + std::to_string(m_progress) + "%");
        } else if (req.actionId == "reset") {
            m_progress = 50;
            publishView(req.requestId, host, "已重置为 50%");
        } else {
            host.sendError(req.requestId, "未知动作 ID：" + req.actionId);
        }
    }

private:
    void publishView(int64_t reqId, ourland::HostChannel &host, const std::string &toast)
    {
        const double sweepDeg = 2.7 * static_cast<double>(m_progress);

        std::ostringstream ui;
        ui << R"({"version":1,"root":{"type":"col","gap":10,"children":[)"
           << R"({"type":"row","gap":8,"children":[)"
           << R"({"type":"text","text":"扩展面板 · 交互仪表盘","weight":"bold"},)"
           << R"({"type":"badge","text":)" << ourland::json::quote(std::to_string(m_progress) + "%") << R"(,"tone":"accent"}]})"
           << R"(,{"type":"canvas","width":220,"height":110,"primitives":[)"
           << R"({"type":"roundRect","x":4,"y":4,"w":212,"h":102,"rx":12,"fill":"surfaceAlt","stroke":"border","strokeWidth":1},)"
           << R"({"type":"arc","cx":56,"cy":55,"r":34,"startAngle":135,"sweepAngle":270,"stroke":"border","strokeWidth":7,"lineCap":"round"},)"
           << R"({"type":"arc","cx":56,"cy":55,"r":34,"startAngle":135,"sweepAngle":)" << sweepDeg << R"(,"stroke":"accent","strokeWidth":7,"lineCap":"round"},)"
           << R"({"type":"text","x":112,"y":46,"text":"声明式 Canvas","color":"fg","size":13,"weight":"bold"},)"
           << R"({"type":"text","x":112,"y":68,"text":"点击下方按钮触发 action","color":"muted","size":11}]})"
           << R"(,{"type":"progress","value":)" << m_progress << R"(,"max":100})"
           << R"(,{"type":"row","gap":8,"children":[)"
           << R"({"type":"button","text":"-10%","actionId":"dec"},)"
           << R"({"type":"button","text":"+10%","actionId":"inc","tone":"accent"},)"
           << R"({"type":"button","text":"重置","actionId":"reset"}]}]}})";

        ourland::PublishPayload p;
        p.title        = "功能注册示例";
        p.summary      = "当前进度 " + std::to_string(m_progress) + "%";
        p.dataJson     = "{\"progress\":" + std::to_string(m_progress) + "}";
        p.uiJson       = ui.str();
        p.capsuleToast = toast;
        host.publish(reqId, p);
    }

    int m_progress = 50;
};

int main()
{
    ExtensionRegisterPlugin plugin;
    return ourland::runPlugin(plugin);
}
