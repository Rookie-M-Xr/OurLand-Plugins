/**
 * @file main.cpp
 * @brief 示例 05：ABI 版本检查示例
 *
 * 演示：
 * 1. 插件通过 abiRequirement() 显式声明所需 ABI Major/Minor 与能力位掩码；
 * 2. SDK 在 initialize 握手阶段自动调用 ourland_check_abi_compatibility()，
 *    当遇到 Major 不一致、宿主 Minor 过低或必需能力缺失时，返回 initialized{ok:false}
 *    并以非零退出码（2）拒绝运行，避免进入实际业务调用；
 * 3. 支持传入命令行参数 --self-test 执行 6 种兼容性矩阵场景的本地自检。
 */

#include <ourland_plugin/plugin_sdk.hpp>

#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

class AbiVersionCheckPlugin final : public ourland::PluginBase {
public:
    OurLandAbiRequirement abiRequirement() const override
    {
        OurLandAbiRequirement req{};
        req.struct_size        = sizeof(OurLandAbiRequirement);
        req.abi_major          = OURLAND_PLUGIN_ABI_MAJOR; // 1
        req.min_abi_minor      = 0u;
        req.max_abi_minor      = 0u; // 0 表示不限制更高向后兼容次版本
        req.required_caps_mask = OURLAND_CAP_D2_JSONLINES | OURLAND_CAP_UI_SCHEMA_V1;
        return req;
    }

    bool onInitialize(const ourland::InitContext &ctx, std::string &errorMessage) override
    {
        (void)errorMessage;
        m_hostApiStr = std::to_string(ctx.hostApiMajor) + "."
                     + std::to_string(ctx.hostApiMinor) + "."
                     + std::to_string(ctx.hostApiPatch);
        m_hostVersion = ctx.hostVersion;
        return true;
    }

    void onRefresh(const ourland::RefreshRequest &req, ourland::HostChannel &host) override
    {
        ourland::PublishPayload p;
        p.title   = "ABI 兼容性校验通过";
        p.summary = "插件 SDK ABI " OURLAND_PLUGIN_ABI_VERSION_STR
                  " <-> 宿主 ABI " + m_hostApiStr
                  + "（OurLand " + (m_hostVersion.empty() ? "unknown" : m_hostVersion) + "）";

        std::ostringstream data;
        data << "{\"pluginAbi\":" << ourland::json::quote(OURLAND_PLUGIN_ABI_VERSION_STR)
             << ",\"hostAbi\":" << ourland::json::quote(m_hostApiStr)
             << ",\"hostVersion\":" << ourland::json::quote(m_hostVersion) << "}";
        p.dataJson = data.str();

        p.uiJson = R"({"version":1,"root":{"type":"col","gap":6,"children":[)"
                   R"({"type":"badge","text":"ABI 1.0.0 兼容","tone":"success"},)"
                   R"({"type":"text","text":)" + ourland::json::quote(p.summary) + R"(,"color":"muted"}]}})";

        host.publish(req.requestId, p);
    }

private:
    std::string m_hostApiStr;
    std::string m_hostVersion;
};

static int runCompatibilityMatrixSelfTest()
{
    struct Case {
        const char *name;
        OurLandHostAbiInfo host;
        OurLandAbiRequirement req;
        OurLandAbiCompatResult expected;
    };

    const Case cases[] = {
        {
            "1. 完全一致 (1.0 == 1.0)",
            {sizeof(OurLandHostAbiInfo), 1, 0, 0, OURLAND_HOST_DEFAULT_CAPS_V1_0},
            {sizeof(OurLandAbiRequirement), 1, 0, 0, OURLAND_CAP_D2_JSONLINES},
            OURLAND_ABI_COMPAT_OK
        },
        {
            "2. 插件次版本低于宿主 (插件 1.0 < 宿主 1.2 -> 向后兼容放行)",
            {sizeof(OurLandHostAbiInfo), 1, 2, 0, OURLAND_HOST_DEFAULT_CAPS_V1_0},
            {sizeof(OurLandAbiRequirement), 1, 0, 0, OURLAND_CAP_D2_JSONLINES},
            OURLAND_ABI_COMPAT_OK_OLDER_PLUGIN
        },
        {
            "3. 插件次版本高于宿主 (插件 1.2 > 宿主 1.0 -> 拒绝)",
            {sizeof(OurLandHostAbiInfo), 1, 0, 0, OURLAND_HOST_DEFAULT_CAPS_V1_0},
            {sizeof(OurLandAbiRequirement), 1, 2, 0, OURLAND_CAP_D2_JSONLINES},
            OURLAND_ABI_COMPAT_ERR_PLUGIN_TOO_NEW
        },
        {
            "4. 主版本不一致 (插件 2.0 != 宿主 1.0 -> 拒绝)",
            {sizeof(OurLandHostAbiInfo), 1, 0, 0, OURLAND_HOST_DEFAULT_CAPS_V1_0},
            {sizeof(OurLandAbiRequirement), 2, 0, 0, OURLAND_CAP_D2_JSONLINES},
            OURLAND_ABI_COMPAT_ERR_MAJOR_MISMATCH
        },
        {
            "5. 宿主缺少插件必需能力位 -> 拒绝",
            {sizeof(OurLandHostAbiInfo), 1, 0, 0, OURLAND_CAP_D2_JSONLINES},
            {sizeof(OurLandAbiRequirement), 1, 0, 0, OURLAND_CAP_D2_JSONLINES | OURLAND_CAP_UI_CANVAS_V1},
            OURLAND_ABI_COMPAT_ERR_MISSING_CAP
        },
        {
            "6. 非法空描述符/运行时不匹配 -> 拒绝",
            {sizeof(OurLandHostAbiInfo), 1, 0, 0, 0},
            {sizeof(OurLandAbiRequirement), 1, 0, 0, 0},
            OURLAND_ABI_COMPAT_ERR_RUNTIME_MISMATCH
        }
    };

    int failed = 0;
    for (int i = 0; i < 6; ++i) {
        const OurLandAbiCompatResult actual = (i == 5)
            ? ourland_check_abi_compatibility(nullptr, &cases[i].req)
            : ourland_check_abi_compatibility(&cases[i].host, &cases[i].req);
        const bool pass = (actual == cases[i].expected);
        std::cout << (pass ? "[PASS] " : "[FAIL] ") << cases[i].name
                  << " -> " << ourland_abi_compat_reason(actual) << "\n";
        if (!pass)
            ++failed;
    }
    return failed == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && std::strcmp(argv[1], "--self-test") == 0) {
        return runCompatibilityMatrixSelfTest();
    }
    AbiVersionCheckPlugin plugin;
    return ourland::runPlugin(plugin);
}
