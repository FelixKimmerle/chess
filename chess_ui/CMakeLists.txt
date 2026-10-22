add_executable(chess_ui
    src/main.cpp
    src/selftest.cpp
    src/app.cpp
    src/board_view.cpp
    src/engine_controller.cpp
    src/piece_textures.cpp
    src/vulkan_context.cpp)
target_link_libraries(chess_ui PRIVATE chess::core imgui stb SDL3::SDL3 Vulkan::Vulkan)
chess_set_warnings(chess_ui)

# Fallback asset location when the executable is run from somewhere unexpected.
target_compile_definitions(chess_ui PRIVATE
    CHESS_UI_SOURCE_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets")

# Ship the assets next to the executable.
add_custom_command(TARGET chess_ui POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/assets $<TARGET_FILE_DIR:chess_ui>/assets
    COMMENT "Copying chess_ui assets")
