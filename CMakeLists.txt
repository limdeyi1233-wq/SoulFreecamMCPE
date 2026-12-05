cmake_minimum_required(VERSION 3.22)
project(soul_freecam CXX)

# preloader SDK 用到了 concepts / 指定初始化器，必须 C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(MOD_ID "soul_freecam" CACHE STRING "模组目录名，也是运行期 id")
set(MOD_NAME "SoulFreecam" CACHE STRING "显示名")
set(MOD_AUTHOR "lim" CACHE STRING "作者")
set(MOD_VERSION "0.8.0" CACHE STRING "版本")

if(ANDROID)
    # ---------------- 手机端：真正的模组 ----------------

    include(FetchContent)
    FetchContent_Declare(
        preloader_android
        GIT_REPOSITORY https://github.com/LiteLDev/preloader-android.git
        GIT_TAG main
    )
    # preloader 自己的 CMakeLists 会拉 nlohmann_json / boost_pfr /
    # magic_enum / fmt / lunasvg，首次配置比较慢，正常。
    FetchContent_MakeAvailable(preloader_android)

    add_library(soul_freecam SHARED
        src/SoulMod.cpp
    )

    target_include_directories(soul_freecam PRIVATE src)

    # 目标名 preloader 来自 SDK 自己的 add_library(preloader SHARED ...)。
    # 如果哪天改名了，这句会报找不到目标，到时对一下。
    target_link_libraries(soul_freecam PRIVATE preloader)

    # ⚠ 补链 SDK 的私有依赖。
    # pl/Config.hpp 是 SDK 的【公开】头文件，但它 include 了 <boost/pfr.hpp>、
    # nlohmann_json、magic_enum 这些东西；而 SDK 内部是以 PRIVATE 方式链接
    # Boost::pfr / nlohmann_json / magic_enum / lunasvg 的，
    # PRIVATE 不会把 include 路径传给调用方，所以编到 pl/Config.hpp 就
    #   fatal error: 'boost/pfr.hpp' file not found
    # 这些目标都是 SDK 里 FetchContent_MakeAvailable 建出来的，父作用域里能直接用。
    target_link_libraries(soul_freecam PRIVATE
        Boost::pfr
        nlohmann_json::nlohmann_json
        magic_enum::magic_enum
        lunasvg::lunasvg
    )

    # 日志那句 __android_log_print 是 SDK 头文件里直接调的。
    # SDK 自己也 find_library(log) 了，但那是 PRIVATE，而且它是在子目录里
    # 设的变量，父作用域看不到，所以这里必须自己找一遍再链上，
    # 否则链接期报：undefined symbol: __android_log_print
    find_library(soul-log-lib log REQUIRED)
    find_library(soul-android-lib android REQUIRED)
    target_link_libraries(soul_freecam PRIVATE
        ${soul-log-lib}
        ${soul-android-lib}
    )

    target_compile_options(soul_freecam PRIVATE -Wall -Wextra -fvisibility=hidden)

    set_target_properties(soul_freecam PROPERTIES PREFIX "lib" OUTPUT_NAME "soul_freecam")
else()
    # ---------------- 电脑端：只编纯逻辑 + 假平台 ----------------
    # 不需要 SDK、不需要 NDK、不需要真机。
    enable_testing()

    add_executable(logic_test
        tests/test_soul.cpp
    )

    target_include_directories(logic_test PRIVATE src)
    target_compile_options(logic_test PRIVATE -Wall -Wextra)

    add_test(NAME logic_test COMMAND logic_test)
endif()
