# Builds the React UI with Vite and embeds it in the app as a zip.
# Skipped entirely in dev-server mode, where the window loads Vite directly.

if(LABEL_UI_DEV_SERVER)
    return()
endif()

find_program(LABEL_NPM NAMES npm.cmd npm REQUIRED)

file(GLOB_RECURSE label_ui_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*"
    "${CMAKE_CURRENT_SOURCE_DIR}/public/*"
    "${CMAKE_SOURCE_DIR}/docs/guide/*.md") # the guide in the Help menu

set(label_ui_zip "${CMAKE_CURRENT_BINARY_DIR}/ui.zip")
set(label_ui_dist "${CMAKE_CURRENT_BINARY_DIR}/dist")

add_custom_command(
    OUTPUT "${label_ui_zip}"
    COMMAND "${LABEL_NPM}" install --no-audit --no-fund
    COMMAND "${LABEL_NPM}" run build -- --outDir "${label_ui_dist}" --emptyOutDir
    COMMAND "${CMAKE_COMMAND}" -E chdir "${label_ui_dist}" "${CMAKE_COMMAND}" -E tar cf "${label_ui_zip}" --format=zip .
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    DEPENDS
        ${label_ui_sources}
        "${CMAKE_CURRENT_SOURCE_DIR}/index.html"
        "${CMAKE_CURRENT_SOURCE_DIR}/package.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/vite.config.ts"
        "${CMAKE_SOURCE_DIR}/product.json"
    COMMENT "Building UI (Vite)"
    VERBATIM)

juce_add_binary_data(LabelUIData NAMESPACE LabelUI HEADER_NAME LabelUIData.h SOURCES "${label_ui_zip}")
