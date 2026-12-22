#ifndef OURLAND_PLUGIN_ABI_VERSION_H
#define OURLAND_PLUGIN_ABI_VERSION_H

/**
 * @file abi_version.h
 * @brief OurLand 插件公共 ABI 版本定义与兼容性判断（纯 C / C++17 兼容）。
 *
 * 设计原则：
 * 1. 插件 ABI 版本 (Major.Minor.Patch) 与 OurLand 主体软件版本（如 1.2.2）严格解耦，
 *    绝不混用主体软件版本号代替 ABI 版本号。
 * 2. 本头文件仅使用标准 C 固定宽度整数类型，无 Qt / STL / 内部头文件依赖。
 * 3. 与当前 OurLand 宿主（kPluginApiVersion = 1）100% 对齐：
 *    OURLAND_PLUGIN_ABI_MAJOR 对应 plugin.json 中的 "apiVersion" 字段与
 *    initialize 握手消息中的 "apiVersion" 字段。
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 当前 SDK 定义的插件 ABI 版本号（对应宿主 kPluginApiVersion = 1 基线） */
#define OURLAND_PLUGIN_ABI_MAJOR 1u
#define OURLAND_PLUGIN_ABI_MINOR 0u
#define OURLAND_PLUGIN_ABI_PATCH 0u

/** 将 Major.Minor.Patch 打包为 32 位无符号整数便于快速比较 */
#define OURLAND_MAKE_ABI_VERSION(major, minor, patch)     ((((uint32_t)(major) & 0xFFu) << 24) | (((uint32_t)(minor) & 0xFFFu) << 12) | ((uint32_t)(patch) & 0xFFFu))

#define OURLAND_PLUGIN_ABI_VERSION_PACKED     OURLAND_MAKE_ABI_VERSION(OURLAND_PLUGIN_ABI_MAJOR, OURLAND_PLUGIN_ABI_MINOR, OURLAND_PLUGIN_ABI_PATCH)

/** 字符串形式（供元数据、日志与握手诊断使用） */
#define OURLAND_PLUGIN_ABI_VERSION_STR "1.0.0"

/** ABI 兼容性检查结果码（固定 int32_t 语义，跨 C/C++ 稳定） */
typedef enum OurLandAbiCompatResult {
    OURLAND_ABI_COMPAT_OK                   = 0, /**< 完全兼容，允许加载与初始化 */
    OURLAND_ABI_COMPAT_OK_OLDER_PLUGIN      = 1, /**< 插件次版本低于宿主，宿主向后兼容，允许加载 */
    OURLAND_ABI_COMPAT_ERR_MAJOR_MISMATCH   = 2, /**< 主版本号不一致（破坏性变更），必须拒绝加载 */
    OURLAND_ABI_COMPAT_ERR_PLUGIN_TOO_NEW   = 3, /**< 插件次版本高于宿主支持上限，必须拒绝加载 */
    OURLAND_ABI_COMPAT_ERR_MISSING_CAP      = 4, /**< 插件声明的必需宿主能力在当前宿主中不存在，必须拒绝加载 */
    OURLAND_ABI_COMPAT_ERR_RUNTIME_MISMATCH = 5  /**< 目标架构或运行时环境不匹配，必须拒绝加载 */
} OurLandAbiCompatResult;

/** 插件向宿主声明的 ABI 需求描述符（纯 C POD，明确布局） */
typedef struct OurLandAbiRequirement {
    uint32_t struct_size;        /**< 必须设为 sizeof(OurLandAbiRequirement)，用于向前兼容扩展 */
    uint32_t abi_major;          /**< 插件要求的 ABI 主版本号（对应 plugin.json apiVersion） */
    uint32_t min_abi_minor;      /**< 插件要求的最低宿主 ABI 次版本号 */
    uint32_t max_abi_minor;      /**< 插件验证过的最高宿主 ABI 次版本号（0 表示不设上限） */
    uint64_t required_caps_mask; /**< 插件必需的宿主能力位掩码（见 OURLAND_CAP_*） */
} OurLandAbiRequirement;

/** 宿主向插件通告的 ABI 能力描述符 */
typedef struct OurLandHostAbiInfo {
    uint32_t struct_size;        /**< 必须设为 sizeof(OurLandHostAbiInfo) */
    uint32_t abi_major;          /**< 宿主当前支持的 ABI 主版本号（当前 OurLand 为 1） */
    uint32_t abi_minor;          /**< 宿主当前实现的 ABI 次版本号（当前基线为 0） */
    uint32_t abi_patch;          /**< 宿主当前 ABI 修订号 */
    uint64_t supported_caps_mask;/**< 宿主支持的能力位掩码 */
} OurLandHostAbiInfo;

/** 宿主能力位掩码定义（与 OurLand 当前已实现能力对齐） */
#define OURLAND_CAP_NONE              (0ull)
#define OURLAND_CAP_D2_JSONLINES      (1ull << 0) /**< D2 stdin/stdout JSON Lines 协议 */
#define OURLAND_CAP_UI_SCHEMA_V1      (1ull << 1) /**< 声明式组件树 UI Schema v1 */
#define OURLAND_CAP_UI_CANVAS_V1      (1ull << 2) /**< 声明式 2D Canvas 12 种图元 */
#define OURLAND_CAP_CAPSULE_TOAST     (1ull << 3) /**< 胶囊临时提醒 capsuleToast */
#define OURLAND_CAP_CAPSULE_SLOT      (1ull << 4) /**< 胶囊常驻位 capsuleSlot */
#define OURLAND_CAP_SETTINGS_SECRETS  (1ull << 5) /**< 设置项与 Windows 凭据管理器隔离存储 */
#define OURLAND_CAP_FULL_CARD_PAGE    (1ull << 6) /**< 第 4 种详情类型 fullCard 完整卡片页 */

/** 当前 OurLand 宿主（apiVersion=1 基线）默认具备的能力集合 */
#define OURLAND_HOST_DEFAULT_CAPS_V1_0     (OURLAND_CAP_D2_JSONLINES | OURLAND_CAP_UI_SCHEMA_V1 | OURLAND_CAP_UI_CANVAS_V1 |      OURLAND_CAP_CAPSULE_TOAST | OURLAND_CAP_CAPSULE_SLOT | OURLAND_CAP_SETTINGS_SECRETS |      OURLAND_CAP_FULL_CARD_PAGE)

/**
 * @brief 判断宿主 ABI 与插件 ABI 需求是否兼容。
 *
 * 兼容性矩阵规则：
 * - host.abi_major != req.abi_major                     -> ERR_MAJOR_MISMATCH（拒绝）
 * - host.abi_minor < req.min_abi_minor                  -> ERR_PLUGIN_TOO_NEW（拒绝）
 * - req.max_abi_minor != 0 && host.abi_minor > req.max  -> ERR_PLUGIN_TOO_NEW（拒绝）
 * - (host.supported_caps_mask & req.required_caps_mask) != req.required_caps_mask
 *                                                       -> ERR_MISSING_CAP（拒绝）
 * - host.abi_minor == req.min_abi_minor                 -> OK（允许）
 * - host.abi_minor > req.min_abi_minor                  -> OK_OLDER_PLUGIN（向后兼容，允许）
 */
static inline OurLandAbiCompatResult ourland_check_abi_compatibility(
    const OurLandHostAbiInfo *host,
    const OurLandAbiRequirement *req)
{
    if (!host || !req) {
        return OURLAND_ABI_COMPAT_ERR_RUNTIME_MISMATCH;
    }
    if (host->abi_major != req->abi_major) {
        return OURLAND_ABI_COMPAT_ERR_MAJOR_MISMATCH;
    }
    if (host->abi_minor < req->min_abi_minor) {
        return OURLAND_ABI_COMPAT_ERR_PLUGIN_TOO_NEW;
    }
    if (req->max_abi_minor != 0u && host->abi_minor > req->max_abi_minor) {
        return OURLAND_ABI_COMPAT_ERR_PLUGIN_TOO_NEW;
    }
    if ((host->supported_caps_mask & req->required_caps_mask) != req->required_caps_mask) {
        return OURLAND_ABI_COMPAT_ERR_MISSING_CAP;
    }
    if (host->abi_minor > req->min_abi_minor) {
        return OURLAND_ABI_COMPAT_OK_OLDER_PLUGIN;
    }
    return OURLAND_ABI_COMPAT_OK;
}

static inline int ourland_abi_compat_is_allowed(OurLandAbiCompatResult res)
{
    return (res == OURLAND_ABI_COMPAT_OK || res == OURLAND_ABI_COMPAT_OK_OLDER_PLUGIN) ? 1 : 0;
}

static inline const char *ourland_abi_compat_reason(OurLandAbiCompatResult res)
{
    switch (res) {
    case OURLAND_ABI_COMPAT_OK:
        return "ABI version matches host exactly";
    case OURLAND_ABI_COMPAT_OK_OLDER_PLUGIN:
        return "Plugin ABI minor is older than host (backward compatible)";
    case OURLAND_ABI_COMPAT_ERR_MAJOR_MISMATCH:
        return "ABI major version mismatch (breaking incompatibility)";
    case OURLAND_ABI_COMPAT_ERR_PLUGIN_TOO_NEW:
        return "Plugin requires a newer host ABI minor version";
    case OURLAND_ABI_COMPAT_ERR_MISSING_CAP:
        return "Host does not provide all required plugin capabilities";
    case OURLAND_ABI_COMPAT_ERR_RUNTIME_MISMATCH:
        return "Runtime environment or ABI descriptor mismatch";
    default:
        return "Unknown ABI compatibility error";
    }
}

#ifdef __cplusplus
}
#endif

#endif /* OURLAND_PLUGIN_ABI_VERSION_H */
