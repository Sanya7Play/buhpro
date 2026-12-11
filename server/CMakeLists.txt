cmake_minimum_required(VERSION 3.21)

project(server LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Sql)

if(WIN32 AND NOT DEFINED OPENSSL_ROOT_DIR)
    set(_BUNDLED_OPENSSL_ROOT "${CMAKE_SOURCE_DIR}/3rdparty/openssl")
    if(EXISTS "${_BUNDLED_OPENSSL_ROOT}/include")
        set(OPENSSL_ROOT_DIR "${_BUNDLED_OPENSSL_ROOT}")
    endif()
endif()

find_package(OpenSSL REQUIRED)

add_executable(server
    DailyAnalyticsReporter.cpp
    DailyAnalyticsReporter.h
    AnalyticsService.cpp
    AnalyticsService.h
    AuthService.cpp
    AuthService.h
    SubscriptionService.cpp
    SubscriptionService.h
    ServerStoragePaths.cpp
    ServerStoragePaths.h
    PersistentStoragePath.h
    main.cpp
    UpdateService.cpp
    UpdateService.h
    UpdateManifest.h
    Connection.cpp
    Connection.h
    DocumentModel.cpp
    DocumentModel.h
    DocumentServerManager.cpp
    DocumentServerManager.h
    DocumentStruct.h
    FileService.cpp
    FileService.h
    ForumRepository.cpp
    ForumRepository.h
    ForumService.cpp
    ForumService.h
    HttpServer.cpp
    HttpServer.h
    Jwt.cpp
    Jwt.h
    PayloadCrypto.cpp
    PayloadCrypto.h
    RateLimiter.cpp
    RateLimiter.h
)

qt_add_resources(server subscription_schema PREFIX "/subscriptions"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/migrations/subscriptions"
    FILES migrations/subscriptions/001_subscriptions.sql)

target_link_libraries(server
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Sql
        OpenSSL::Crypto
        OpenSSL::SSL
)

if(MSVC)
    target_compile_options(server PRIVATE /utf-8)
endif()

if(WIN32)
    target_link_libraries(server
        PRIVATE
            crypt32
            user32
            gdi32
            advapi32
    )
endif()

# Deploy the PDF worker next to the server binary (including multi-config builds).
add_custom_target(analytics_report_assets ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:server>/analytics"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/analytics_pdf.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/analytics_report.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/report-requirements.txt"
        "$<TARGET_FILE_DIR:server>/analytics"
    VERBATIM)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/report_fonts")
    add_custom_command(TARGET analytics_report_assets POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/report_fonts"
            "$<TARGET_FILE_DIR:server>/analytics/report_fonts"
        VERBATIM)
endif()
add_dependencies(server analytics_report_assets)

option(SERVER_BUILD_REPORT_TESTS "Build daily report scheduler test" OFF)
if(SERVER_BUILD_REPORT_TESTS)
    enable_testing()
    add_executable(daily_scheduler_test DailyAnalyticsReporter.cpp DailyAnalyticsReporter.h
        tests/daily_scheduler_test.cpp)
    target_include_directories(daily_scheduler_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(daily_scheduler_test PRIVATE Qt6::Core)
    add_test(NAME daily_scheduler COMMAND daily_scheduler_test)
endif()
