cmake_minimum_required(VERSION 3.16)
project(TowerDefenseSDL3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 REQUIRED CONFIG)
# 顯示中文用的 SDL3_ttf（Mac 安裝：brew install sdl3_ttf）
find_package(SDL3_ttf REQUIRED CONFIG)

add_executable(${PROJECT_NAME}
    TowerDefGame/main.cpp
)

target_link_libraries(${PROJECT_NAME} PRIVATE SDL3_ttf::SDL3_ttf SDL3::SDL3)

# 編譯完成後把 allies/ 圖片複製到執行檔旁邊，確保 Mac 與 Windows 都找得到素材
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/TowerDefGame/allies"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/allies"
)

# 字型也要複製到執行檔旁邊
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/TowerDefGame/fonts"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/fonts"
)
