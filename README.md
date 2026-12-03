# 定型机网关 / Forming Machine Gateway

基于 **STM32F103RC** 的定型机（染整设备）工况监测网关。设备在现场用 Modbus RTU 轮询三台从机，把温度、压力、能耗数据在 1.8 寸屏上显示并做阈值报警，同时经 4G 模组以 MQTT 上报到中移 OneNET 云平台，并接收云端下发指令。

## 功能

- **Modbus RTU 主站**：轮询 E5CC 温控表、压力变送器、能耗仪表三台从机，带掉线检测与 5 秒限频告警
- **4G 上云**：Air780E 模组 AT 指令驱动，MQTT 接入 OneNET，属性上报 + 命令订阅回复
- **本地界面**：ST7735 1.8 寸 LCD（160×128 横屏）+ 4 个按键
- **阈值报警**：温度/压力越限判断，LED 与蜂鸣提示
- **天气获取**：通过心知天气 HTTP 接口取当地天气（裸 TCP 拼 HTTP/1.0 报文）
- **调度**：TIM3 1 ms 时基，中断只置位、主循环消费

## 硬件

| 项目 | 型号 / 说明 |
| --- | --- |
| 主控 | STM32F103RC，Cortex-M3，256 KB Flash / 48 KB RAM |
| 4G 模组 | Air780E，USART2（PA2/PA3），115200-8-N-1 |
| 显示屏 | ST7735 1.8" TFT，128×160，4 线软件 SPI（PB5~PB9） |
| 现场总线 | RS485 / Modbus RTU，UART4 |
| 调试口 | USART1 |
| 按键 | EXTI0/1/4/9_5 四键 |

## 目录结构

```
定型机网关/
├─ Application/       业务层：4G 上报、云命令、Modbus 数据处理、UI、报警、阈值、速度
├─ CORE/              CMSIS 内核文件与启动文件
├─ HARDWARE/          外设驱动：4G、LCD、ADC、DAC、EXTI、LED、MODBUS、TIMER
├─ SYSTEM/            延时、串口、sys 等基础支持
├─ STM32F10X_FWLib/   标准外设库
├─ FreeModbus/        Modbus RTU 协议栈（从机/主机裁剪版）
├─ ThirdParty/        cJSON
└─ Project/           Keil 工程（定型机网关.uvprojx）、main.c、中断入口
```

## 编译

1. 安装 **Keil MDK 5** 与 STM32F1 器件支持包（Device Family Pack）
2. 复制 `Application/App_4g/App_secrets.example.h` 为同目录下的 `App_secrets.h`，填入自己的 OneNET 三元组与心知天气 Key
3. 用 Keil 打开 `Project/定型机网关.uvprojx`，编译并下载

> `App_secrets.h` 已被 `.gitignore` 排除，不会被提交到仓库。

## 配置说明

`Application/App_4g/App_secrets.h` 需要三项凭据：

| 宏 | 说明 |
| --- | --- |
| `APP_4G_PRODUCT_ID` | OneNET 产品 ID |
| `APP_4G_DEVICE_NAME` | OneNET 设备名称 |
| `APP_4G_MQTT_TOKEN` | 设备访问令牌，用 OneNET 控制台的 token 工具生成（`res` 需编码为 `products%2F{产品ID}%2Fdevices%2F{设备名}`，`et` 为过期 Unix 时间戳） |
| `APP_4G_WX_KEY` | 心知天气免费版 API Key |

## 说明

- 源码为 **GBK 编码**（Keil 默认），在 GitHub 网页上中文注释可能显示为乱码；用支持 GBK 的编辑器（Keil、VS Code + GBK 插件）打开正常。
- 编译产物（`OBJ/`、`Project/Listings/` 等）不纳入版本库，克隆后需自行编译。