#pragma once

// 客户端、服务端和打包脚本读取同一版本文件；协议版本独立，不能随发布号漂移。
namespace FrameLabVersion {
inline constexpr char Application[] = "0.5.1-preview";
inline constexpr char Api[] = "1.0.0";
inline constexpr char Analyzer[] = "1";
}
