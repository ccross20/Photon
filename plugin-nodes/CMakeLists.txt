cmake_minimum_required(VERSION 3.14)

project(plugin-nodes LANGUAGES CXX)

set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 REQUIRED COMPONENTS Core Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Widgets)

set(SOURCES
    plugin-nodes-global.h
    pluginnodes.cpp
    pluginnodes.h
    canvas/canvasreader.h
    canvas/canvasreader.cpp
    canvas/canvaswriter.h
    canvas/canvaswriter.cpp
    canvas/drawellipse.h
    canvas/drawellipse.cpp
    canvas/drawrectangle.h
    canvas/drawrectangle.cpp
    canvas/fadecanvas.h
    canvas/fadecanvas.cpp
    canvas/renderstroke.h
    canvas/renderstroke.cpp
    color/colorfromhsv.h
    color/colorfromhsv.cpp
    color/randomcolornode.h
    color/randomcolornode.cpp
    fixture/lookattarget.h
    fixture/lookattarget.cpp
    fixture/lookindirection.h
    fixture/lookindirection.cpp
    fixture/mirrorpantilt.h
    fixture/mirrorpantilt.cpp
    fixture/beamangles.h
    fixture/setfixturecolor.h
    fixture/setfixturecolor.cpp
    fixture/setfixturedimmer.h
    fixture/setfixturedimmer.cpp
    fixture/setfixturefocus.h
    fixture/setfixturefocus.cpp
    fixture/setfixturepan.h
    fixture/setfixturepan.cpp
    fixture/setfixtureslot.h
    fixture/setfixtureslot.cpp
    fixture/setfixturestrobe.h
    fixture/setfixturestrobe.cpp
    fixture/setfixturetilt.h
    fixture/setfixturetilt.cpp
    fixture/setfixturezoom.h
    fixture/setfixturezoom.cpp
    math/circlenode.h
    math/circlenode.cpp
    math/noisenode.h
    math/noisenode.cpp
)

add_library(plugin-nodes SHARED ${SOURCES}
    nodes-resources.qrc
    fixture-list/fixturelistrandomsubsetnode.h fixture-list/fixturelistrandomsubsetnode.cpp
    fixture-list/fixturelistintervalsubsetnode.h fixture-list/fixturelistintervalsubsetnode.cpp
    fixture/setfixtureslotrotation.h fixture/setfixtureslotrotation.cpp
    fixture/setfixtureprismrotation.h fixture/setfixtureprismrotation.cpp
    color-palette/colorpalettenode.h color-palette/colorpalettenode.cpp
    color-palette/colorfromcolorpalette.h color-palette/colorfromcolorpalette.cpp
    animation/timer.h animation/timer.cpp
    math/randomnumbernode.h math/randomnumbernode.cpp
    falloff/linearfalloffnode.h falloff/linearfalloffnode.cpp
    falloff/randomfalloffnode.h falloff/randomfalloffnode.cpp
    falloff/spatialfalloffnode.h falloff/spatialfalloffnode.cpp
    animation/pulsenode.h animation/pulsenode.cpp
    animation/oscillatornode.h animation/oscillatornode.cpp
    animation/timenode.h animation/timenode.cpp
    animation/beatreducernode.h animation/beatreducernode.cpp
    animation/retimenode.h animation/retimenode.cpp
    math/stopwatchnode.h math/stopwatchnode.cpp
    color-palette/fadecolorpalettenode.h color-palette/fadecolorpalettenode.cpp
    color-palette/colortheorypalettenode.h color-palette/colortheorypalettenode.cpp
    color/sparklenode.h color/sparklenode.cpp
    pixel/pixelsfromfixturelist.h pixel/pixelsfromfixturelist.cpp
    pixel/setpixelcolor.h pixel/setpixelcolor.cpp
    pixel/pixellistrandomizenode.h pixel/pixellistrandomizenode.cpp
    pixel/pixellistsubsetnode.h pixel/pixellistsubsetnode.cpp
    pixel/pixellistintervalsubsetnode.h pixel/pixellistintervalsubsetnode.cpp
    pixel/holidaylightsnode.h pixel/holidaylightsnode.cpp
    math/remapvaluenode.h math/remapvaluenode.cpp
    utils/djconnectornode.h utils/djconnectornode.cpp
    fixture/scatterbeams.h fixture/scatterbeams.cpp
    fixture-list/fixturelistmergenode.h fixture-list/fixturelistmergenode.cpp
    fixture-list/fixturelistsortnode.h fixture-list/fixturelistsortnode.cpp
    fixture-list/fixturelistrandomizenode.h fixture-list/fixturelistrandomizenode.cpp
    fixture-list/fixturelistsubsetnode.h fixture-list/fixturelistsubsetnode.cpp
    midi/midicuenode.h midi/midicuenode.cpp
    midi/midicontrollernode.h midi/midicontrollernode.cpp
    math/ifnode.h math/ifnode.cpp)

target_include_directories(plugin-nodes PUBLIC ../keira)
target_link_libraries(plugin-nodes PRIVATE Qt${QT_VERSION_MAJOR}::Core)
target_link_libraries(plugin-nodes PRIVATE Qt${QT_VERSION_MAJOR}::Widgets
)

#target_compile_definitions(plugin-visualizer PRIVATE PLUGINVISUALIZER_LIBRARY)
target_link_libraries(plugin-nodes PRIVATE keira)
target_link_libraries(plugin-nodes PRIVATE photon-core)

set_target_properties(plugin-nodes PROPERTIES
                      RUNTIME_OUTPUT_DIRECTORY_DEBUG "${PROJECT_BINARY_DIR}/../photon-desktop/extensions/nodes/"
                      RUNTIME_OUTPUT_DIRECTORY_RELEASE "${PROJECT_BINARY_DIR}/../photon-desktop/extensions/nodes/"
                      LIBRARY_OUTPUT_DIRECTORY_DEBUG "${PROJECT_BINARY_DIR}/../photon-desktop/extensions/nodes/"
                      LIBRARY_OUTPUT_DIRECTORY_RELEASE "${PROJECT_BINARY_DIR}/../photon-desktop/extensions/nodes/"
                      OUTPUT_NAME "nodes"
                      PREFIX ""
)

if(EXISTS "${PROJECT_SOURCE_DIR}/support-files")
    add_custom_command(TARGET plugin-nodes POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/support-files" "${PROJECT_BINARY_DIR}/../photon-desktop/extensions/nodes/"
    )
endif()

