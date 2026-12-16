#pragma once

// 统一控制 Core 库导出/导入的宏
// 用法：在 Core 库的 .vcxproj / .pro 中定义 CORE_LIB，表示在编译 Core 本身。
// 其他项目不定义 CORE_LIB，会自动使用 __declspec(dllimport)（如果是动态库模式）。

#if defined(_WIN32) || defined(_WIN64)
    #if defined(CORE_STATIC)          // 使用方以静态方式链接 Core.lib 时定义，不导入/导出
        #define CORE_EXPORT
    #elif defined(CORE_LIB)           // 编译 Core 库本身时定义
        #define CORE_EXPORT __declspec(dllexport)
    #else
        #define CORE_EXPORT __declspec(dllimport)
    #endif
#else
    // 非 Windows 平台（例如 Linux/clang），简单处理为可见性控制
    #if __GNUC__ >= 4
        #define CORE_EXPORT __attribute__((visibility("default")))
    #else
        #define CORE_EXPORT
    #endif
#endif

// 如果你暂时只做静态库，也可以简单写成：
// #define CORE_EXPORT
// 但建议保留上面的实现，未来切换为 dll 时不用改头文件。