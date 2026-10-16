cmake_minimum_required(VERSION 3.25)

# The product name and identifiers live only in product.json, so renaming the
# app later is a one-file edit. CMake reads it here; the UI imports it in Vite.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/product.json" LABEL_PRODUCT_JSON)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS product.json)
foreach(key name id version company bundleId projectExtension)
    string(JSON LABEL_PRODUCT_${key} GET "${LABEL_PRODUCT_JSON}" ${key})
endforeach()

project(${LABEL_PRODUCT_id} VERSION ${LABEL_PRODUCT_version} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ON: the window loads the Vite dev server (hot reload while editing the UI).
# OFF: the built UI is zipped and embedded in the executable.
option(LABEL_UI_DEV_SERVER "Load the UI from the Vite dev server instead of embedding it" OFF)
set(LABEL_UI_DEV_SERVER_URL "http://localhost:5173" CACHE STRING "Vite dev server URL")

add_subdirectory(external/JUCE)
add_subdirectory(external/tracktion_engine/modules)
add_subdirectory(ui)
add_subdirectory(engine)
