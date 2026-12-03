#ifndef __APP_SECRETS_H
#define __APP_SECRETS_H

/* ==========================================================================
 * 设备与云平台凭据（不随仓库提交）
 *
 * 用法：把本文件复制成同目录下的 App_secrets.h，填入自己的值。
 *       App_secrets.h 已被 .gitignore 排除，不会被推到 GitHub 上。
 * ========================================================================== */

/* ---------------- 中移 OneNET 设备三元组 ----------------
 * 控制台 → 产品 → 设备详情可查产品ID与设备名称；
 * 访问令牌用 OneNET 的 token 生成工具得到，注意两个坑：
 *   1) res 必须编码成 products%2F{产品ID}%2Fdevices%2F{设备名}
 *   2) et 是过期时间戳（Unix 秒），不是设备名
 */
#define APP_4G_PRODUCT_ID       "你的产品ID"
#define APP_4G_DEVICE_NAME      "你的设备名称"
#define APP_4G_MQTT_TOKEN       "version=2018-10-31&res=...&et=...&method=md5&sign=..."

/* ---------------- 心知天气 API Key ----------------
 * https://www.seniverse.com/ 免费版，必须用 http 不能用 https
 */
#define APP_4G_WX_KEY           "你的心知天气APIKey"

#endif