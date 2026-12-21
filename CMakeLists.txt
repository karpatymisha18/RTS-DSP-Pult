cmake_minimum_required(VERSION 3.24)
project(RTS_DSP_Pult LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

option(RTS_DSP_PULT_BUILD_OPENRTS_ARM "Build the native OpenRTS 0.75.1 dispatcher workstation" ON)

if(WIN32)
  add_subdirectory(pult)

  if(RTS_DSP_PULT_BUILD_OPENRTS_ARM)
    # Use the official 0.75.1 ARM and route/track parsers as the base.
    # Local dispatcher and RTS DSP integration will be developed here.
    set(OPENRTS_BUILD_VIEWER ON CACHE BOOL "" FORCE)
    set(OPENRTS_BUILD_GAME OFF CACHE BOOL "" FORCE)
    set(OPENRTS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(OPENRTS_ENABLE_GLFW ON CACHE BOOL "" FORCE)
    set(OPENRTS_ENABLE_WGPU ON CACHE BOOL "" FORCE)
    set(OPENRTS_ENABLE_RMLUI OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(openrts_0751
      GIT_REPOSITORY https://github.com/SmileDoge/openRTS.git
      GIT_TAG v0.75.1
      GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(openrts_0751)

    # Add the RTS DSP protocol as a second, independent TCP backend in the ARM window.
    target_sources(openrts_arm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/arm/rts_dsp_panel.cpp")
    target_include_directories(openrts_arm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/arm")
    target_link_libraries(openrts_arm PRIVATE ws2_32)

    set(_openrts_arm_main "${openrts_0751_SOURCE_DIR}/arm/src/main.cpp")
    file(READ "${_openrts_arm_main}" _openrts_arm_main_text)
    if(NOT _openrts_arm_main_text MATCHES "rts_dsp_panel.hpp")
    set(_openrts_arm_include_anchor "#include \"sound.hpp\"\n")
    set(_openrts_arm_include_replacement "#include \"sound.hpp\"\n#include \"rts_dsp_panel.hpp\"\n")
    string(FIND "${_openrts_arm_main_text}" "${_openrts_arm_include_anchor}" _openrts_arm_include_at)
    if(_openrts_arm_include_at EQUAL -1)
      message(FATAL_ERROR "OpenRTS 0.75.1 ARM source include integration point was not found")
    endif()
    string(REPLACE "${_openrts_arm_include_anchor}" "${_openrts_arm_include_replacement}" _openrts_arm_main_text "${_openrts_arm_main_text}")
    set(_openrts_arm_frame_anchor "            const bool open = sim ? sim->frame(now, capturing && !live ? 0.0 : now - last, capturing && !live) : demo->frame(now, capturing);\n")
    set(_openrts_arm_frame_replacement "            const bool open = sim ? sim->frame(now, capturing && !live ? 0.0 : now - last, capturing && !live) : demo->frame(now, capturing);\n            arm::draw_rts_dsp_panel(); // Keep RTS DSP connection available before a route/simulator is loaded.\n")
    string(FIND "${_openrts_arm_main_text}" "${_openrts_arm_frame_anchor}" _openrts_arm_frame_at)
    if(_openrts_arm_frame_at EQUAL -1)
      message(FATAL_ERROR "OpenRTS 0.75.1 ARM frame integration point was not found")
    endif()
    string(REPLACE "${_openrts_arm_frame_anchor}" "${_openrts_arm_frame_replacement}" _openrts_arm_main_text "${_openrts_arm_main_text}")

    # The upstream ARM already knows how to enumerate and parse real routes.
    # Give it the MSTS/RTS installation discovered from the Windows registry
    # when the operator has not supplied an explicit route root.
    set(_openrts_arm_anchor "            options.routes.list = arm::list_routes;\n            options.routes.open = arm::open_route;\n")
    set(_openrts_arm_replacement "            options.routes.list = arm::list_routes;\n            options.routes.open = arm::open_route;\n            if (options.route_root.empty()) {\n                if (const auto registered = core::registered_installation())\n                    options.route_root = *registered;\n            }\n")
    string(FIND "${_openrts_arm_main_text}" "${_openrts_arm_anchor}" _openrts_arm_anchor_at)
    if(_openrts_arm_anchor_at EQUAL -1)
      message(FATAL_ERROR "OpenRTS 0.75.1 ARM route-root integration point was not found")
    endif()
    string(REPLACE "${_openrts_arm_anchor}" "${_openrts_arm_replacement}" _openrts_arm_main_text "${_openrts_arm_main_text}")
    file(WRITE "${_openrts_arm_main}" "${_openrts_arm_main_text}")
    endif()

    # Resolve the fetched upstream source before patching its remembered-route startup path.
    set(_openrts_workplace_source "${openrts_0751_SOURCE_DIR}/dispatch/src/workplace.cpp")
    # Do not synchronously rebuild the previously selected RTS route in Workplace::open().
    # That runs before the ARM window and its independent RTS DSP connection are created.
    # Route loading remains available from the route picker, which uses the background worker.
    set(_openrts_restore_route_anchor [=[    if (options.line_default && !options.layouts.empty() && options.route.empty() && options.routes.open && options.play.empty() && options.connect.empty())]=])
    set(_openrts_restore_route_replacement [=[    if (false && options.line_default && !options.layouts.empty() && options.route.empty() && options.routes.open && options.play.empty() && options.connect.empty())]=])
    file(READ "${_openrts_workplace_source}" _openrts_workplace_text)
    if(NOT _openrts_workplace_text MATCHES "RTS-DSP-Pult deferred route restore")
      string(FIND "${_openrts_workplace_text}" "${_openrts_restore_route_anchor}" _openrts_restore_route_at)
      if(_openrts_restore_route_at EQUAL -1)
        message(FATAL_ERROR "OpenRTS 0.75.1 remembered-route restore point was not found")
      endif()
      string(REPLACE "${_openrts_restore_route_anchor}" "${_openrts_restore_route_replacement}" _openrts_workplace_text "${_openrts_workplace_text}")
      string(REPLACE "    // Or the route that was open last, with the seat taken there (the game's folder moved away: the\n" "    // RTS-DSP-Pult deferred route restore: keep startup responsive; choose the route from the UI.\n    // Or the route that was open last, with the seat taken there (the game's folder moved away: the\n" _openrts_workplace_text "${_openrts_workplace_text}")
      file(WRITE "${_openrts_workplace_source}" "${_openrts_workplace_text}")
    endif()

    # Read the route's .rtst with the official format reader as part of route loading.
    set(_openrts_route_source "${openrts_0751_SOURCE_DIR}/arm/src/route_source.cpp")
    file(READ "${_openrts_route_source}" _openrts_route_source_text)

    # Route parser breadcrumbs survive a native crash and identify the last entered stage.
    if(NOT _openrts_route_source_text MATCHES "RTS-DSP-Pult route diagnostics")
      set(_openrts_diag_include_anchor "#include <chrono>\n")
      set(_openrts_diag_include_replacement "#include <chrono>\n#include <fstream> // RTS-DSP-Pult route diagnostics\n")
      string(REPLACE "${_openrts_diag_include_anchor}" "${_openrts_diag_include_replacement}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_helper_anchor "namespace {\n")
      set(_openrts_diag_helper_replacement [=[
namespace {
void route_trace(const char* stage) {
    std::error_code ec;
    const auto dir = fs::temp_directory_path(ec);
    if (ec) return;
    std::ofstream log(dir / "RTS-DSP-Pult-route-load.log", std::ios::app);
    if (log) { log << stage << '\n'; log.flush(); }
}
]=])
      string(REPLACE "${_openrts_diag_helper_anchor}" "${_openrts_diag_helper_replacement}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_0 [=[sim::LineResult out;]=])
      set(_openrts_diag_replacement_0 [=[sim::LineResult out;
    route_trace("open_route: entered");
]=])
      string(REPLACE "${_openrts_diag_anchor_0}" "${_openrts_diag_replacement_0}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_1 [=[core::Vfs vfs;]=])
      set(_openrts_diag_replacement_1 [=[route_trace("open_route: mounting installation");
    core::Vfs vfs;
]=])
      string(REPLACE "${_openrts_diag_anchor_1}" "${_openrts_diag_replacement_1}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_2 [=[vfs.build_index();]=])
      set(_openrts_diag_replacement_2 [=[vfs.build_index();
    route_trace("open_route: VFS index built");
]=])
      string(REPLACE "${_openrts_diag_anchor_2}" "${_openrts_diag_replacement_2}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_3 [=[const auto network = path ? simulation::TrackNetwork::load(vfs, *path, &error) : nullptr;]=])
      set(_openrts_diag_replacement_3 [=[route_trace("open_route: TrackNetwork::load begin");
    const auto network = path ? simulation::TrackNetwork::load(vfs, *path, &error) : nullptr;
    route_trace("open_route: TrackNetwork::load end");
]=])
      string(REPLACE "${_openrts_diag_anchor_3}" "${_openrts_diag_replacement_3}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_4 [=[const auto database = formats::load_route_database(vfs, *path);]=])
      set(_openrts_diag_replacement_4 [=[route_trace("open_route: .rtsdb load begin");
    const auto database = formats::load_route_database(vfs, *path);
    route_trace("open_route: .rtsdb load end");
]=])
      string(REPLACE "${_openrts_diag_anchor_4}" "${_openrts_diag_replacement_4}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_5 [=[auto built = sg::build_route_line(*network, database);]=])
      set(_openrts_diag_replacement_5 [=[route_trace("open_route: build_route_line begin");
    auto built = sg::build_route_line(*network, database);
    route_trace("open_route: build_route_line end");
]=])
      string(REPLACE "${_openrts_diag_anchor_5}" "${_openrts_diag_replacement_5}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_6 [=[auto files = sg::console_files(*built.line, route, core::fold_case(route), sg::RouteBuildOptions{}.search);]=])
      set(_openrts_diag_replacement_6 [=[route_trace("open_route: console_files begin");
    auto files = sg::console_files(*built.line, route, core::fold_case(route), sg::RouteBuildOptions{}.search);
    route_trace("open_route: console_files end");
]=])
      string(REPLACE "${_openrts_diag_anchor_6}" "${_openrts_diag_replacement_6}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_7 [=[auto loaded = sim::load_line(std::move(texts));]=])
      set(_openrts_diag_replacement_7 [=[route_trace("open_route: sim::load_line begin");
    auto loaded = sim::load_line(std::move(texts));
    route_trace("open_route: sim::load_line end");
]=])
      string(REPLACE "${_openrts_diag_anchor_7}" "${_openrts_diag_replacement_7}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_8 [=[const auto definition = formats::load_route_definition(vfs, *path);]=])
      set(_openrts_diag_replacement_8 [=[route_trace("open_route: route definition begin");
    const auto definition = formats::load_route_definition(vfs, *path);
    route_trace("open_route: route definition end");
]=])
      string(REPLACE "${_openrts_diag_anchor_8}" "${_openrts_diag_replacement_8}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_9 [=[auto imported = timetables::import_rts_activities(vfs, *path, names);]=])
      set(_openrts_diag_replacement_9 [=[route_trace("open_route: activity import begin");
        auto imported = timetables::import_rts_activities(vfs, *path, names);
        route_trace("open_route: activity import end");
]=])
      string(REPLACE "${_openrts_diag_anchor_9}" "${_openrts_diag_replacement_9}" _openrts_route_source_text "${_openrts_route_source_text}")
      set(_openrts_diag_anchor_10 [=[out.line = std::move(line);]=])
      set(_openrts_diag_replacement_10 [=[out.line = std::move(line);
    route_trace("open_route: completed");
]=])
      string(REPLACE "${_openrts_diag_anchor_10}" "${_openrts_diag_replacement_10}" _openrts_route_source_text "${_openrts_route_source_text}")
      file(WRITE "${_openrts_route_source}" "${_openrts_route_source_text}")
    endif()

    if(NOT _openrts_route_source_text MATCHES "load_route_grass")
    set(_openrts_grass_include_anchor "#include <openrts/formats/route_database.hpp>\n")
    set(_openrts_grass_include_replacement "#include <openrts/formats/route_database.hpp>\n#include <openrts/formats/route_grass.hpp>\n")
    string(FIND "${_openrts_route_source_text}" "${_openrts_grass_include_anchor}" _openrts_grass_include_at)
    if(_openrts_grass_include_at EQUAL -1)
      message(FATAL_ERROR "OpenRTS route grass include integration point was not found")
    endif()
    string(REPLACE "${_openrts_grass_include_anchor}" "${_openrts_grass_include_replacement}" _openrts_route_source_text "${_openrts_route_source_text}")
    set(_openrts_database_anchor "    const auto database = formats::load_route_database(vfs, *path);\n")
    set(_openrts_database_replacement "    const auto database = formats::load_route_database(vfs, *path);\n    const auto grass = formats::load_route_grass(vfs, *path);\n")
    string(FIND "${_openrts_route_source_text}" "${_openrts_database_anchor}" _openrts_database_at)
    if(_openrts_database_at EQUAL -1)
      message(FATAL_ERROR "OpenRTS route database integration point was not found")
    endif()
    string(REPLACE "${_openrts_database_anchor}" "${_openrts_database_replacement}" _openrts_route_source_text "${_openrts_route_source_text}")
    set(_openrts_note_anchor "               static_cast<int>(in.routes.size()), seconds);\n")
    set(_openrts_note_replacement "               static_cast<int>(in.routes.size()), seconds);\n    if (grass && grass->ok()) note += trf(\"; .rtst: %d texture rules, grass distances %.1f/%.1f m\", static_cast<int>(grass->grounds.size()), grass->from_track, grass->from_road);\n    else if (grass) note += trf(\"; .rtst error: %s\", grass->error.c_str());\n    else note += tr(\"; .rtst: file not found\");\n")
    string(FIND "${_openrts_route_source_text}" "${_openrts_note_anchor}" _openrts_note_at)
    if(_openrts_note_at EQUAL -1)
      message(FATAL_ERROR "OpenRTS route note integration point was not found")
    endif()
    string(REPLACE "${_openrts_note_anchor}" "${_openrts_note_replacement}" _openrts_route_source_text "${_openrts_route_source_text}")
    file(WRITE "${_openrts_route_source}" "${_openrts_route_source_text}")
    endif()

    # Instrument the route-line builder to isolate the failing derivation stage.
    set(_openrts_route_line_source "${openrts_0751_SOURCE_DIR}/signalling/route/route_line.cpp")
    file(READ "${_openrts_route_line_source}" _openrts_route_line_text)
    if(NOT _openrts_route_line_text MATCHES "RTS-DSP-Pult route-line diagnostics")
      string(REPLACE "#include <cstdio>\n" "#include <cstdio>\n#include <fstream> // RTS-DSP-Pult route-line diagnostics\n#include <filesystem>\n" _openrts_route_line_text "${_openrts_route_line_text}")
      set(_openrts_line_trace_anchor "namespace {\n")
      set(_openrts_line_trace_replacement [=[
namespace {
void route_line_trace(const char* stage) {
    std::error_code ec;
    const auto dir = std::filesystem::temp_directory_path(ec);
    if (ec) return;
    std::ofstream log(dir / "RTS-DSP-Pult-route-load.log", std::ios::app);
    if (log) { log << stage << '\\n'; log.flush(); }
}
]=])
      string(REPLACE "${_openrts_line_trace_anchor}" "${_openrts_line_trace_replacement}" _openrts_route_line_text "${_openrts_route_line_text}")
      string(REPLACE "    line->track = route_track(network, database);\n    line->stations = derive_stations(line->track, network, database);"
        "    route_line_trace(\"build_route_line: route_track begin\");\n    line->track = route_track(network, database);\n    route_line_trace(\"build_route_line: route_track end\");\n    route_line_trace(\"build_route_line: derive_stations begin\");\n    line->stations = derive_stations(line->track, network, database);\n    route_line_trace(\"build_route_line: derive_stations end\");"
        _openrts_route_line_text "${_openrts_route_line_text}")
      string(REPLACE "    line->diagrams.resize(line->stations.stations.size());"
        "    route_line_trace(\"build_route_line: diagrams begin\");\n    line->diagrams.resize(line->stations.stations.size());"
        _openrts_route_line_text "${_openrts_route_line_text}")
      string(REPLACE "        auto& d = line->diagrams[i];"
        "        route_line_trace(\"build_route_line: diagram station begin\");\n        auto& d = line->diagrams[i];"
        _openrts_route_line_text "${_openrts_route_line_text}")
      string(REPLACE "            d.made = true;"
        "            d.made = true;\n            route_line_trace(\"build_route_line: diagram station end\");"
        _openrts_route_line_text "${_openrts_route_line_text}")
      string(REPLACE "    line->diagrams_ms = since(t0);"
        "    line->diagrams_ms = since(t0);\n    route_line_trace(\"build_route_line: diagrams end\");"
        _openrts_route_line_text "${_openrts_route_line_text}")
      string(REPLACE "    line->names = route_names(line->stations, line->diagrams, edits);\n    auto built = build_route(line->track, line->stations, line->names, options);"
        "    route_line_trace(\"build_route_line: route_names begin\");\n    line->names = route_names(line->stations, line->diagrams, edits);\n    route_line_trace(\"build_route_line: route_names end\");\n    route_line_trace(\"build_route_line: build_route begin\");\n    auto built = build_route(line->track, line->stations, line->names, options);\n    route_line_trace(\"build_route_line: build_route end\");"
        _openrts_route_line_text "${_openrts_route_line_text}")
      file(WRITE "${_openrts_route_line_source}" "${_openrts_route_line_text}")
    endif()

    # Route parsing runs on a worker thread. Keep this integration tolerant of
    # harmless upstream formatting changes: replace only the stable call expression.
    set(_openrts_workplace_source "${openrts_0751_SOURCE_DIR}/dispatch/src/workplace.cpp")
    file(READ "${_openrts_workplace_source}" _openrts_workplace_text)
    if(NOT _openrts_workplace_text MATCHES "RTS route load exception")
      set(_openrts_route_job_anchor "job.line = open(root, name, job.note);")
      set(_openrts_route_job_replacement "try {\n                job.line = open(root, name, job.note);\n            } catch (const std::exception& e) {\n                job.line.error = std::string(\"RTS route load exception: \" ) + e.what();\n            } catch (...) {\n                job.line.error = \"RTS route load exception: unknown error\";\n            }")
      string(FIND "${_openrts_workplace_text}" "${_openrts_route_job_anchor}" _openrts_route_job_at)
      if(_openrts_route_job_at EQUAL -1)
        message(FATAL_ERROR "OpenRTS 0.75.1 route worker integration point was not found")
      endif()
      string(REPLACE "${_openrts_route_job_anchor}" "${_openrts_route_job_replacement}" _openrts_workplace_text "${_openrts_workplace_text}")
      file(WRITE "${_openrts_workplace_source}" "${_openrts_workplace_text}")
    endif()

    # The route picker owns a fixed-size UTF-8 edit buffer. Seed it from the
    # detected installation (or the last manually selected root) so the
    # registered route directory is actually used by the UI, not just stored
    # in WorkplaceOptions.
    file(READ "${_openrts_workplace_source}" _openrts_workplace_text)
    if(NOT _openrts_workplace_text MATCHES "RTS-DSP-Pult route root initialization")
      set(_openrts_route_root_anchor [=[    impl->options = options;
    impl->fonts = fonts;
]=])
      set(_openrts_route_root_replacement [=[    impl->options = options;
    // RTS-DSP-Pult route root initialization
    if (!options.route_root.empty()) {
        const auto root_text = utf8(options.route_root);
        std::snprintf(impl->route_root, sizeof(impl->route_root), "%s", root_text.c_str());
    } else if (!options.layouts.empty()) {
        if (const auto saved_root = read_file(options.layouts / "rts-root.txt"))
            std::snprintf(impl->route_root, sizeof(impl->route_root), "%s", saved_root->c_str());
    }
    impl->fonts = fonts;
]=])
      string(FIND "${_openrts_workplace_text}" "${_openrts_route_root_anchor}" _openrts_route_root_at)
      if(_openrts_route_root_at EQUAL -1)
        message(FATAL_ERROR "OpenRTS 0.75.1 Workplace initialization point was not found")
      endif()
      string(REPLACE "${_openrts_route_root_anchor}" "${_openrts_route_root_replacement}" _openrts_workplace_text "${_openrts_workplace_text}")
      file(WRITE "${_openrts_workplace_source}" "${_openrts_workplace_text}")
    endif()

    # Keep a route-start failure inside the ARM instead of unwinding through
    # the ImGui frame loop. The worker already converts parser exceptions;
    # this also covers timetable/simulator construction after route selection.
    file(READ "${_openrts_workplace_source}" _openrts_workplace_text)
    if(NOT _openrts_workplace_text MATCHES "RTS-DSP-Pult guarded route start")
      set(_openrts_start_route_anchor [=[    void start_route() {
        if (!route_built) return;
        const auto built = std::move(*route_built);
        route_built.reset();
        route_open = false;
        take_route(built.line.line, built.note, route_seat);
    }]=])
      set(_openrts_start_route_replacement [=[    void start_route() {
        if (!route_built) return;
        const auto built = std::move(*route_built);
        route_built.reset();
        route_open = false;
        // RTS-DSP-Pult guarded route start
        try {
            if (!built.line.line || !built.line.line->infra) {
                route_error = "Cannot start selected route: no valid infrastructure.";
                route_open = true;
                say(route_error, Tone::error);
                return;
            }
            // A DSP desk indexes the line's station layouts by infrastructure station ID.
            // Reject incomplete route results before they can reach LocalSession/Desk.
            if (built.line.line->infra->stations.empty() ||
                built.line.line->stations.size() != built.line.line->infra->stations.size()) {
                route_error = "Cannot start selected route: station infrastructure/layout data is empty or inconsistent.";
                route_open = true;
                say(route_error, Tone::error);
                return;
            }
            if (route_seat[0] == 0 ||
                built.line.line->infra->station(route_seat) == signalling::StationId::none) {
                route_error = "Cannot start selected route: the selected DSP station is not present in the route.";
                route_open = true;
                say(route_error, Tone::error);
                return;
            }
            take_route(built.line.line, built.note, route_seat);
        } catch (const std::exception& e) {
            route_error = std::string("Cannot start selected route: ") + e.what();
            route_open = true;
            say(route_error, Tone::error);
        } catch (...) {
            route_error = "Cannot start selected route: unknown error";
            route_open = true;
            say(route_error, Tone::error);
        }
    }]=])
      string(FIND "${_openrts_workplace_text}" "${_openrts_start_route_anchor}" _openrts_start_route_at)
      if(_openrts_start_route_at EQUAL -1)
        message(FATAL_ERROR "OpenRTS 0.75.1 start_route integration point was not found")
      endif()
      string(REPLACE "${_openrts_start_route_anchor}" "${_openrts_start_route_replacement}" _openrts_workplace_text "${_openrts_workplace_text}")
      file(WRITE "${_openrts_workplace_source}" "${_openrts_workplace_text}")
    endif()

    # Do not let a malformed route result reach the station picker or simulator.
    file(READ "${_openrts_workplace_source}" _openrts_workplace_text)
    if(NOT _openrts_workplace_text MATCHES "route result has no infrastructure")
      set(_openrts_route_result_anchor "} else if (simulator && !on_line) { // (a server's line taken meanwhile: the route is dropped)")
      set(_openrts_route_result_replacement "} else if (simulator && !on_line && done.line.line && done.line.line->infra) { // RTS-DSP-Pult: validate route result before UI use")
      string(FIND "${_openrts_workplace_text}" "${_openrts_route_result_anchor}" _openrts_route_result_at)
      if(_openrts_route_result_at EQUAL -1)
        message(FATAL_ERROR "OpenRTS 0.75.1 route result validation point was not found")
      endif()
      string(REPLACE "${_openrts_route_result_anchor}" "${_openrts_route_result_replacement}" _openrts_workplace_text "${_openrts_workplace_text}")
      set(_openrts_route_invalid_anchor [=[                route_open = true;
            } else if (simulator && !on_line && done.line.line && done.line.line->infra) {]=])
      set(_openrts_route_invalid_replacement [=[                route_open = true;
            } else if (done.line.ok() && (!done.line.line || !done.line.line->infra)) {
                route_error = "Route load returned no infrastructure; check the route's .tdb/.rtsdb data.";
                route_open = true;
            } else if (simulator && !on_line && done.line.line && done.line.line->infra) {]=])
      string(FIND "${_openrts_workplace_text}" "${_openrts_route_invalid_anchor}" _openrts_route_invalid_at)
      if(_openrts_route_invalid_at EQUAL -1)
        message(FATAL_ERROR "OpenRTS 0.75.1 invalid route result fallback point was not found")
      endif()
      string(REPLACE "${_openrts_route_invalid_anchor}" "${_openrts_route_invalid_replacement}" _openrts_workplace_text "${_openrts_workplace_text}")
      file(WRITE "${_openrts_workplace_source}" "${_openrts_workplace_text}")
    endif()
  endif()
else()
  message(FATAL_ERROR "RTS-DSP-Pult and the native OpenRTS ARM currently target Windows.")
endif()
