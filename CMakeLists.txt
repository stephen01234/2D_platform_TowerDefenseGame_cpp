cmake_minimum_required(VERSION 3.16)
project(TowerDefenseSDL3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 REQUIRED CONFIG)

add_executable(${PROJECT_NAME}
    TowerDefGame/main.cpp
)

target_link_libraries(${PROJECT_NAME} PRIVATE SDL3::SDL3)

# 編譯完成後把 picture/ 圖片、sound/ 音效、背景音樂複製到執行檔旁邊，確保 Mac 與 Windows 都找得到素材
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/TowerDefGame/picture"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/picture"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/TowerDefGame/sound"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/sound"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/TowerDefGame/The_Datun_Siege.mp3"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/The_Datun_Siege.mp3"
)
