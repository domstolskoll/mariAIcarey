cmake_minimum_required(VERSION 3.15)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(MidiSinger VERSION 0.1.0)

add_subdirectory(third_party/dpf)

file(GLOB ODDVOICES_SOURCES third_party/oddvoices/src/*.cpp)

if(APPLE)
  set(MIDISINGER_TARGETS vst3 au clap)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "")
else()
  set(MIDISINGER_TARGETS vst3 clap)
endif()

dpf_add_plugin(MidiSinger
  TARGETS ${MIDISINGER_TARGETS}
  FILES_DSP
      src/PluginDSP.cpp
      ${ODDVOICES_SOURCES}
  FILES_UI
      src/PluginUI.cpp
      third_party/dpf-widgets/opengl/DearImGui.cpp)

target_include_directories(MidiSinger PUBLIC
  src
  third_party/oddvoices/src
  third_party/dpf-widgets/generic
  third_party/dpf-widgets/opengl)

if(MINGW)
  # Ship a self-contained DLL (no libstdc++/libgcc/winpthread DLLs needed).
  target_link_options(MidiSinger PUBLIC -static -static-libgcc -static-libstdc++)
  foreach(t MidiSinger-vst3 MidiSinger-clap)
    if(TARGET ${t})
      target_link_options(${t} PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
  endforeach()
endif()

# Copy dictionary + voices into the VST3 bundle's Resources folder.
set(MIDISINGER_RES ${CMAKE_CURRENT_SOURCE_DIR}/resources)
# On macOS every format is a bundle (Contents/MacOS/<binary>), so all get a Resources folder.
if(APPLE)
  set(MIDISINGER_BUNDLED MidiSinger-vst3 MidiSinger-au MidiSinger-clap)
else()
  set(MIDISINGER_BUNDLED MidiSinger-vst3)
endif()
foreach(t ${MIDISINGER_BUNDLED})
  if(TARGET ${t})
    add_custom_command(TARGET ${t} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${MIDISINGER_RES}
              $<TARGET_FILE_DIR:${t}>/../Resources)
  endif()
endforeach()
