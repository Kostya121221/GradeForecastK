cmake_minimum_required(VERSION 3.16)
project(GradeForecast LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Wpedantic)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
find_package(PostgreSQL REQUIRED)
find_package(Threads REQUIRED)

add_library(gf_rules_core STATIC src/core/course_rules.cpp src/core/analysis.cpp src/core/input.cpp)
target_include_directories(gf_rules_core PUBLIC src/core)
target_link_libraries(gf_rules_core PUBLIC Qt6::Core)

add_executable(gf_server
    src/server/server.cpp
    src/server/service.cpp
    src/server/database.cpp
    src/server/journal_service.cpp
)
file(GLOB queries CONFIGURE_DEPENDS database/queries/*.sql)
qt_add_resources(gf_server "queries" PREFIX "/" BASE "${CMAKE_CURRENT_SOURCE_DIR}/database/queries" FILES ${queries})
target_link_libraries(gf_server PRIVATE gf_rules_core PostgreSQL::PostgreSQL microhttpd Threads::Threads)

add_library(gf_windows STATIC
    src/client/client.cpp
    src/client/admin.cpp
    src/client/journal/academic.cpp
    src/client/journal/journal_widgets.cpp
    src/client/journal/plan_editor.cpp
    src/client/journal/scenario.cpp
    src/client/reports/journal_reports.cpp
    src/client/reports/risk_file.cpp
    src/client/reports/report_export.cpp
)
target_include_directories(gf_windows PUBLIC src/client src/client/journal src/client/reports)
target_link_libraries(gf_windows PUBLIC gf_rules_core Qt6::Widgets curl zip)

add_executable(gf_client src/client/main.cpp src/client/profiles.cpp src/client/panel.cpp)
target_link_libraries(gf_client PRIVATE gf_windows crypto)

add_executable(gf_test
    tests/integration/test.cpp
    tests/integration/check_reports.cpp
    tests/integration/test_windows.cpp
)
target_link_libraries(gf_test PRIVATE gf_windows)

add_executable(gf_rules tests/unit/check_rules.cpp)
target_link_libraries(gf_rules PRIVATE gf_rules_core)
