# 测试环境快照

开始性能记录时，主窗口调用 BenchmarkEnvironmentSnapshot::capture，将一次只读系统探测保存进 BenchmarkSession::environmentSnapshot。采集不改变分辨率、刷新率、电源计划、显卡驱动或游戏配置，不启动命令行，不读取游戏内存。

包含32个固定字段：冻结时间、系统及版本、架构、处理器、核心/逻辑处理器数量、安装/可用/剩余内存、内存条数与配置速率、所选显卡及驱动、专用/共享显存、型号ID、显示器与定位来源、当前输出尺寸/刷新率/缩放/色深/高级色彩、电源及电池/计划、游戏程序名与文件版本、帧生成配置、画质来源与缓存时间。不可读取的字段显示未获取；未找到游戏窗口时明确记录主屏来源。显示器输出不等同游戏内部渲染分辨率，所选测试显卡也不代表切换游戏实际运行显卡。

内存使用系统容量与SMBIOS Type17配置速率，DDR单位为MT/s；显存是驱动报告值，共享显存字段是上限。驱动只按所选适配器精确匹配；高级色彩旧接口只能确认HDR/WCG综合状态，不单独断言HDR。帧生成只从游戏保存配置中明确的字段读取，不根据型号或驱动覆盖猜测，更不证明游戏正在运行该功能。

快照与记录一起经过JSON、SQLite及摘要、报告和分享图保存，旧文件没有附件则保持没有附件。内容参与去重，空读取值在序列化前后使用相同规范。历史比较关注驱动、系统、内存配置、刷新率、显示尺寸、电源和帧生成变化，忽略冻结时间及剩余内存波动。报告默认只显示摘要，完整环境可带动画展开；分享图片附完整环境表。

实现参考只读官方接口：[GetSystemFirmwareTable](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getsystemfirmwaretable)、[SMBIOS 3.8 Type17](https://www.dmtf.org/sites/default/files/standards/documents/DSP0134_3.8.0.pdf)、[DXGI驱动版本查询](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiadapter-checkinterfacesupport)、[QueryDisplayConfig](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-querydisplayconfig)。
