#ifndef OURLAND_PLUGIN_PROTOCOL_H
#define OURLAND_PLUGIN_PROTOCOL_H

/**
 * @file protocol.h
 * @brief OurLand D2 独立进程插件 JSON Lines 协议常量与上限定义。
 *
 * 所有常量均与主体软件 src/plugins/PluginTypes.h、PluginD2Runner.cpp、
 * PluginUiSchema.h 与 PluginImporter.h 保持 100% 一致。
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 协议与导入安全硬上限（与宿主源码一一对应） ---- */
#define OURLAND_PROTOCOL_API_VERSION          1       /**< PluginTypes.h: kPluginApiVersion */
#define OURLAND_MAX_MESSAGE_BYTES             65536u  /**< 64 KiB: 单条 JSON Line 上限 */
#define OURLAND_D2_DEFAULT_HANDSHAKE_MS       5000u   /**< 默认握手超时 */
#define OURLAND_D2_DEFAULT_REQUEST_MS         8000u   /**< 默认刷新/动作响应超时 */
#define OURLAND_D2_DEFAULT_IDLE_MS            60000u  /**< 默认空闲退出超时 */
#define OURLAND_D2_SHUTDOWN_GRACE_MS          1500u   /**< shutdown 优雅退出宽限期 */
#define OURLAND_MAX_CONSECUTIVE_FAILURES      3u      /**< 连续失败 3 次触发熔断自动停用 */

#define OURLAND_CAPSULE_TOAST_MIN_MS          1500u   /**< capsuleToastDurationMs 最小夹紧值 */
#define OURLAND_CAPSULE_TOAST_DEFAULT_MS      4000u   /**< capsuleToastDurationMs 默认值 */
#define OURLAND_CAPSULE_TOAST_MAX_MS          10000u  /**< capsuleToastDurationMs 最大夹紧值 */

/* ---- UI Schema 渲染硬上限（对应 PluginUiSchema.h） ---- */
#define OURLAND_UI_MAX_PAYLOAD_BYTES          65536u  /**< 64 KiB 单次 UI 载荷 */
#define OURLAND_UI_MAX_NODES                  128u    /**< 组件树最大节点数 */
#define OURLAND_UI_MAX_DEPTH                  12u     /**< 组件树最大嵌套深度 */
#define OURLAND_UI_MAX_CANVAS_PRIMITIVES      256u    /**< 单个 canvas 最大图元数 */
#define OURLAND_UI_MAX_PATH_COMMANDS          128u    /**< SVG path 最大指令数 */
#define OURLAND_UI_MAX_GRADIENT_STOPS         8u      /**< 渐变最大色标数 */
#define OURLAND_UI_MAX_IMAGE_DIMENSION        512u    /**< 本地 PNG 最大宽高（像素） */
#define OURLAND_UI_MAX_TOTAL_IMAGE_BYTES      524288u /**< 512 KiB 单插件累计 PNG 体积上限 */

/* ---- 插件包导入上限（对应 PluginImporter.h） ---- */
#define OURLAND_IMPORT_MAX_ZIP_BYTES          (32u * 1024u * 1024u) /**< 32 MiB ZIP 上限 */
#define OURLAND_IMPORT_MAX_EXTRACTED_BYTES    (64u * 1024u * 1024u) /**< 64 MiB 解压上限 */
#define OURLAND_IMPORT_MAX_FILE_COUNT         500u                  /**< 最多 500 个文件 */

/* ---- 宿主 -> 插件 JSON Lines 消息 type 常量 ---- */
#define OURLAND_MSG_HOST_INITIALIZE           "initialize"
#define OURLAND_MSG_HOST_REFRESH              "refresh"
#define OURLAND_MSG_HOST_ACTION               "action"
#define OURLAND_MSG_HOST_SETTINGS_UPDATED     "settings_updated"
#define OURLAND_MSG_HOST_SHUTDOWN             "shutdown"

/* ---- 插件 -> 宿主 JSON Lines 消息 type 常量 ---- */
#define OURLAND_MSG_PLUGIN_INITIALIZED        "initialized"
#define OURLAND_MSG_PLUGIN_PUBLISH            "publish"
#define OURLAND_MSG_PLUGIN_ERROR              "error"
#define OURLAND_MSG_PLUGIN_SHUTDOWN_ACK       "shutdown_ack"

/* ---- 清单 detailKind 合法取值 ---- */
#define OURLAND_DETAIL_KIND_SERVICE           "service"
#define OURLAND_DETAIL_KIND_CARD              "card"
#define OURLAND_DETAIL_KIND_WINDOW            "window"
#define OURLAND_DETAIL_KIND_FULL_CARD         "fullCard"

#ifdef __cplusplus
}
#endif

#endif /* OURLAND_PLUGIN_PROTOCOL_H */
