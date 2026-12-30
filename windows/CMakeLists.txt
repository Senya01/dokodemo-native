cmake_minimum_required(VERSION 3.21)

project(dokodemo_windows LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC OR MSVC_VERSION LESS 1930 OR MSVC_VERSION GREATER_EQUAL 1950)
    message(FATAL_ERROR "Use Visual Studio 2022 with its C++ desktop tools.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Select an x64 generator.")
endif()

set(DOKODEMO_USER_TABLES_DIR "" CACHE PATH "Directory containing the two locally generated headers")
foreach(header IN ITEMS audio_catalog.h recovered/ksc_dispatch_addresses.h)
    if(NOT DOKODEMO_USER_TABLES_DIR OR NOT EXISTS "${DOKODEMO_USER_TABLES_DIR}/${header}")
        message(FATAL_ERROR "Missing generated header ${header}. See windows/README.md.")
    endif()
endforeach()

function(configure_cpp target)
    target_compile_features(${target} PUBLIC cxx_std_17)
    set_target_properties(${target} PROPERTIES
        CXX_EXTENSIONS OFF
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_compile_options(${target} PRIVATE /W4 /EHsc /permissive- /Zc:__cplusplus /utf-8 /Brepro)
endfunction()

set(core_manifest "${CMAKE_CURRENT_SOURCE_DIR}/src/core-sources.txt")
set(windows_manifest "${CMAKE_CURRENT_SOURCE_DIR}/src/windows-sources.txt")
set(game_manifest "${CMAKE_CURRENT_SOURCE_DIR}/src/game-sources.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${core_manifest}" "${windows_manifest}" "${game_manifest}")
file(STRINGS "${core_manifest}" core_sources)
file(STRINGS "${windows_manifest}" windows_sources)
file(STRINGS "${game_manifest}" game_sources)

add_library(dokodemo-core STATIC ${core_sources})
configure_cpp(dokodemo-core)
# Give the selected pair precedence over old in-source exports.
target_include_directories(dokodemo-core PUBLIC "${DOKODEMO_USER_TABLES_DIR}" src)
target_link_libraries(dokodemo-core PRIVATE bcrypt)

add_library(dokodemo-win32 STATIC ${windows_sources})
configure_cpp(dokodemo-win32)
target_include_directories(dokodemo-win32 PRIVATE src/platform/audio_ffmpeg_headers)
target_compile_definitions(dokodemo-win32 PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(dokodemo-win32 PUBLIC dokodemo-core PRIVATE bcrypt xinput9_1_0 gdi32 winmm ws2_32 iphlpapi)

add_executable(dokodemo-game WIN32 ${game_sources})
configure_cpp(dokodemo-game)
target_compile_definitions(dokodemo-game PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(dokodemo-game PRIVATE dokodemo-win32 user32 gdi32 shell32)
target_link_options(dokodemo-game PRIVATE /INCREMENTAL:NO /Brepro)
set_target_properties(dokodemo-game PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/game")
foreach(configuration IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set_target_properties(dokodemo-game PROPERTIES RUNTIME_OUTPUT_DIRECTORY_${configuration} "${CMAKE_BINARY_DIR}/game")
endforeach()

set(game_inventory "")
foreach(target IN ITEMS dokodemo-core dokodemo-win32 dokodemo-game)
    string(APPEND game_inventory "${target}\t$<JOIN:$<TARGET_PROPERTY:${target},SOURCES>,;>\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/native-targets-$<CONFIG>.txt" CONTENT "${game_inventory}")

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        set(project_args "")
        if(CMAKE_GENERATOR MATCHES "^Visual Studio")
            list(APPEND project_args --projects "${CMAKE_CURRENT_BINARY_DIR}")
        endif()
        add_test(NAME native-map-targets COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_native_targets.py"
            --manifest "${CMAKE_CURRENT_BINARY_DIR}/native-targets-$<CONFIG>.txt" ${project_args})
    endif()
    foreach(test IN ITEMS ksc_save_graph retail_savedata_envelope room_input_gate room_word_reading radial_wipe profile_date)
        add_executable(${test}-tests "tools/${test}_tests.cpp")
        configure_cpp(${test}-tests)
        target_link_libraries(${test}-tests PRIVATE dokodemo-core)
        add_test(NAME ${test} COMMAND ${test}-tests)
    endforeach()

    add_executable(controller-input-tests tools/presentation_input_tests.cpp)
    configure_cpp(controller-input-tests)
    target_link_libraries(controller-input-tests PRIVATE dokodemo-win32)
    add_test(NAME controller-input COMMAND controller-input-tests)
    add_executable(framebuffer-memory-tests tools/framebuffer_memory_tests.cpp)
    configure_cpp(framebuffer-memory-tests)
    target_compile_definitions(framebuffer-memory-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(framebuffer-memory-tests PRIVATE dokodemo-win32 gdi32)
    add_test(NAME game-native-framebuffer COMMAND framebuffer-memory-tests)
    add_test(NAME game-mesh-overlap COMMAND framebuffer-memory-tests --overlap)

    add_executable(audio-null-queue-tests tools/audio_native_test.cpp)
    configure_cpp(audio-null-queue-tests)
    target_link_libraries(audio-null-queue-tests PRIVATE dokodemo-win32)
    add_test(NAME game-null-pcm COMMAND audio-null-queue-tests --null-queue)

    add_executable(room-meeting-channel-tests tools/room_meeting_channel_tests.cpp)
    configure_cpp(room-meeting-channel-tests)
    target_link_libraries(room-meeting-channel-tests PRIVATE dokodemo-win32)
    if(Python3_Interpreter_FOUND)
        add_test(NAME game-network-channel COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py"
            channel "$<TARGET_FILE:room-meeting-channel-tests>")
        set_tests_properties(game-network-channel PROPERTIES PROCESSORS 2)
    endif()

    set(DOKODEMO_GAME_TEST_MEDIA_DIR "" CACHE PATH "Optional game package containing locally prepared media")
    if(DOKODEMO_GAME_TEST_MEDIA_DIR)
        find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
        if(NOT EXISTS "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile/toro-introduction.bin" OR
           NOT EXISTS "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/iso/PSP_GAME/USRDIR/data/DATA.BP")
            message(FATAL_ERROR "Prepare game media with tools/package_game_media.py before enabling local-media tests.")
        endif()
        add_executable(startup-logo-sequence-tests tools/startup_logo_sequence_tests.cpp)
        configure_cpp(startup-logo-sequence-tests)
        target_link_libraries(startup-logo-sequence-tests PRIVATE dokodemo-core)
        add_test(NAME game-logo-sequence COMMAND startup-logo-sequence-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/title")
        if(EXISTS "${DOKODEMO_GAME_TEST_MEDIA_DIR}/decoder")
            add_executable(title-transition-tests tools/title_transition_tests.cpp)
            configure_cpp(title-transition-tests)
            target_compile_definitions(title-transition-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
            target_link_libraries(title-transition-tests PRIVATE dokodemo-win32)
            add_test(NAME game-title-transition COMMAND title-transition-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
            add_test(NAME game-audio-frame COMMAND title-transition-tests
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --audio-frame)
            add_test(NAME game-music-rotation COMMAND title-transition-tests
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --music-rotation)
            add_test(NAME game-effect-voices COMMAND title-transition-tests
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --effect-voices)
            add_test(NAME game-music-banks COMMAND title-transition-tests
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --music-banks)
            add_test(NAME game-startup-to-room COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_windows_startup.py"
                "$<TARGET_FILE:dokodemo-game>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
            add_test(NAME game-startup-audio COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_windows_startup.py"
                "$<TARGET_FILE:dokodemo-game>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --probe audio)
            add_test(NAME game-startup-power COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_windows_startup.py"
                "$<TARGET_FILE:dokodemo-game>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --probe power)
            add_test(NAME game-relocated-startup COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_windows_startup.py"
                "$<TARGET_FILE:dokodemo-game>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --probe media)
        endif()

        add_executable(post-profile-tests tools/post_profile_tests.cpp src/game/verify_startup_room.cpp)
        configure_cpp(post-profile-tests)
        target_link_libraries(post-profile-tests PRIVATE dokodemo-win32)
        add_test(NAME game-save-fields COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-save-fields)
        add_test(NAME game-save-field-layout COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/room_save_field_index.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        add_test(NAME game-post-profile COMMAND post-profile-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        add_test(NAME game-destination-scenes COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --destination-resources)
        add_test(NAME game-destination-seasons COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --destination-seasons)
        add_test(NAME game-room-timed-actions COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --timed-actions)
        add_test(NAME game-room-shadows COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-shadows)
        add_test(NAME game-staff-roll COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --staff-roll)
        add_test(NAME game-end-card COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --end-card)
        add_test(NAME game-room-chests COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-chests)
        add_test(NAME game-destination-objects COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --destination-objects)
        add_test(NAME game-destination-shadows COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --destination-shadows)
        add_test(NAME game-destination-signs COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --destination-signs)
        add_test(NAME game-room-curves COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-curves)
        add_test(NAME game-diary-pages COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --diary-pages)
        add_test(NAME game-gift-motion COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --gift-motion)
        add_test(NAME game-gift-clock COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --gift-clock)
        add_test(NAME game-room-emission COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-emission)
        add_test(NAME game-room-culling COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-culling)
        add_test(NAME game-room-reflections COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-reflections)
        add_test(NAME game-room-additive COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-additive)
        add_test(NAME game-gift-catalogue COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --gift-catalogue)
        add_test(NAME game-room-menu-matrix COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --room-menu-matrix)
        add_test(NAME game-calendar-diary COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --calendar-diary)
        add_test(NAME game-topic-conditions COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
            "$<TARGET_FILE:room-talk-state-tests>" --topic-conditions)
        add_test(NAME game-actor-script-index COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_script_index.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
            --loaded "$<TARGET_FILE:room-talk-state-tests>")
        add_test(NAME game-robo-visitor-35023 COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_robo_visitor.py"
            "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        set_tests_properties(game-robo-visitor-35023 PROPERTIES LABELS "extended" TIMEOUT 1800)
        add_test(NAME game-card-diary COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --card-diary)
        add_test(NAME game-scene-layers COMMAND post-profile-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --scene-layers)
        add_executable(room-television-tests tools/room_television_tests.cpp)
        configure_cpp(room-television-tests)
        target_link_libraries(room-television-tests PRIVATE dokodemo-core)
        add_test(NAME game-room-television COMMAND room-television-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        add_executable(room-inventory-routes-tests tools/room_inventory_routes_tests.cpp)
        configure_cpp(room-inventory-routes-tests)
        target_link_libraries(room-inventory-routes-tests PRIVATE dokodemo-core)
        add_test(NAME game-inventory-actions COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
            "$<TARGET_FILE:room-inventory-routes-tests>" --inventory)
        add_executable(room-contact-tests tools/room_contact_tests.cpp src/game/verify_startup_room.cpp)
        configure_cpp(room-contact-tests)
        target_link_libraries(room-contact-tests PRIVATE dokodemo-win32)
        foreach(action IN ITEMS talk lesson)
            add_test(NAME game-toro-resume-${action} COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_resume_contact.py"
                "$<TARGET_FILE:room-contact-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${action}")
        endforeach()
        add_test(NAME game-toro-room-continuity COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_continuity.py"
            "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" 0
            --toro "$<TARGET_FILE:room-contact-tests>")
        set_tests_properties(game-toro-room-continuity PROPERTIES LABELS "extended" TIMEOUT 4800 COST 5)
        add_test(NAME game-toro-earned-stay COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_toro_earned_stay.py"
            "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        set_tests_properties(game-toro-earned-stay PROPERTIES LABELS "extended" TIMEOUT 14400 COST 100)
        foreach(partner IN ITEMS robo usagi inu kaeru)
            add_test(NAME game-${partner}-earned-stay COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_companion_earned.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --actor "${partner}")
            set_tests_properties(game-${partner}-earned-stay PROPERTIES LABELS "extended" TIMEOUT 14400 COST 100)
        endforeach()
        foreach(companion IN ITEMS robo usagi inu kaeru)
            add_test(NAME game-${companion}-linked-stay COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_companion_stay.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --actor "${companion}")
            set_tests_properties(game-${companion}-linked-stay PROPERTIES LABELS "extended" TIMEOUT 7200 COST 99)
        endforeach()
        add_test(NAME game-toro-ending COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_toro_ending.py"
            "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        add_test(NAME game-seam-calendar COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_toro_ending.py"
            "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --calendar)
        set(DOKODEMO_GAME_RECOVERY_TEST_SLOT "" CACHE PATH "Local protected slot for the recovery matrix")
        if(DOKODEMO_GAME_RECOVERY_TEST_SLOT)
            add_executable(retail-slot-recovery-tests tools/retail_slot_recovery_tests.cpp)
            configure_cpp(retail-slot-recovery-tests)
            target_compile_definitions(retail-slot-recovery-tests PRIVATE UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
            target_link_libraries(retail-slot-recovery-tests PRIVATE dokodemo-core)
            add_test(NAME game-save-recovery COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_slot_recovery.py" "$<TARGET_FILE:retail-slot-recovery-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${DOKODEMO_GAME_RECOVERY_TEST_SLOT}")
        endif()
        add_test(NAME game-record-stage COMMAND "$<TARGET_FILE:post-profile-tests>" --record-stages)
        add_test(NAME game-contact-to-save COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_contact_save.py"
            "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        set(DOKODEMO_GAME_MEETING_TEST_SLOT "" CACHE PATH "Local Toro slot without friend cards for the meeting tests")
        if(DOKODEMO_GAME_MEETING_TEST_SLOT)
            add_test(NAME game-peer-card COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py" cards "$<TARGET_FILE:post-profile-tests>"
                --package "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --source "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-peer-card-repeat COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py" repeat "$<TARGET_FILE:post-profile-tests>"
                --package "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --source "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-peer-mail COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py" mail "$<TARGET_FILE:post-profile-tests>"
                --package "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --source "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-peer-card-removal COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py" removal "$<TARGET_FILE:post-profile-tests>"
                --package "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --source "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-peer-gift COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py" gifts "$<TARGET_FILE:post-profile-tests>"
                --package "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --source "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-shiritori-rank COMMAND post-profile-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                --shiritori-rank)
            add_test(NAME game-shiritori-board COMMAND post-profile-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                --shiritori-board "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-shiritori-cues COMMAND post-profile-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                --shiritori-cues "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-peer-shiritori COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py" shiritori "$<TARGET_FILE:post-profile-tests>"
                --package "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --source "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            add_test(NAME game-seam-links COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_meetings.py" linked "$<TARGET_FILE:post-profile-tests>"
                --package "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --source "${DOKODEMO_GAME_MEETING_TEST_SLOT}")
            # Count the native children of each launcher against CTest's job limit.
            # The repeat test also runs five independent invalid-card cases together.
            set_tests_properties(game-peer-mail game-peer-card-removal game-seam-links PROPERTIES PROCESSORS 2)
            set_tests_properties(game-peer-card game-peer-gift game-peer-shiritori PROPERTIES PROCESSORS 3)
            set_tests_properties(game-peer-card-repeat PROPERTIES PROCESSORS 5)
        endif()
        set(DOKODEMO_GAME_DEPARTED_TEST_SLOT "" CACHE PATH "Local completed Toro slot for the new adoption test")
        if(DOKODEMO_GAME_DEPARTED_TEST_SLOT)
            add_executable(room-readoption-tests tools/room_readoption_tests.cpp)
            configure_cpp(room-readoption-tests)
            target_link_libraries(room-readoption-tests PRIVATE dokodemo-win32)
            add_test(NAME game-readoption COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_readoption.py"
                "$<TARGET_FILE:room-readoption-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${DOKODEMO_GAME_DEPARTED_TEST_SLOT}")
            add_test(NAME game-title-clock COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_readoption.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${DOKODEMO_GAME_DEPARTED_TEST_SLOT}" --title-clock)
            add_test(NAME game-room-memories COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_memories.py"
                "$<TARGET_FILE:room-readoption-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${DOKODEMO_GAME_DEPARTED_TEST_SLOT}")
        endif()
        set(DOKODEMO_GAME_OUTING_TEST_SLOT "" CACHE PATH "Local Toro slot with a learned word for the outing routes")
        if(DOKODEMO_GAME_OUTING_TEST_SLOT)
            add_test(NAME game-out-and-back COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_outings.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${DOKODEMO_GAME_OUTING_TEST_SLOT}")
            set_tests_properties(game-out-and-back PROPERTIES PROCESSORS 3)
        endif()
        if(EXISTS "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile/robo-outings.bin")
            add_test(NAME game-named-outings COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_outings.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --named)
            add_test(NAME game-named-outing-roofs COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_outings.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --named --roofs)
            set_tests_properties(game-named-outings game-named-outing-roofs PROPERTIES PROCESSORS 3)
        endif()
        add_test(NAME game-starting-outings COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_actor_outing_masks.py"
            "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        set_tests_properties(game-starting-outings PROPERTIES PROCESSORS 2)
        add_test(NAME game-robo-introduction COMMAND post-profile-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --robo-introduction 1)
        add_test(NAME game-room-menus COMMAND post-profile-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --robo-home)
        foreach(actor IN ITEMS usagi inu kaeru)
            add_test(NAME game-${actor}-introduction COMMAND post-profile-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --${actor}-introduction)
        endforeach()

        set(actor_id 0)
        foreach(actor IN ITEMS robo usagi inu kaeru)
            math(EXPR actor_id "${actor_id} + 1")
            foreach(action IN ITEMS talk lesson)
                add_test(NAME game-${actor}-resume-${action} COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_resume_contact.py"
                    "$<TARGET_FILE:room-contact-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                    "${action}" --actor "${actor_id}")
                set_tests_properties(game-${actor}-resume-${action} PROPERTIES LABELS "extended" TIMEOUT 1500)
            endforeach()
            add_test(NAME game-${actor}-ending COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_toro_ending.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --actor "${actor}")
            set_tests_properties(game-${actor}-ending PROPERTIES LABELS "extended" TIMEOUT 1800 COST 3)
            add_test(NAME game-${actor}-menu-save COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_contact_save.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --menu "${actor_id}")
            add_test(NAME game-${actor}-room-continuity COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_continuity.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}")
            set_tests_properties(game-${actor}-room-continuity PROPERTIES LABELS "extended" TIMEOUT 4800 COST 5)
            add_test(NAME game-${actor}-additional-outings COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_outings.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --extra "${actor}" --jobs 2)
            set_tests_properties(game-${actor}-additional-outings PROPERTIES LABELS "extended" TIMEOUT 5400 PROCESSORS 2 COST 10)
            foreach(lesson IN ITEMS cancel film robot)
                add_test(NAME game-${actor}-lesson-${lesson} COMMAND post-profile-tests
                    "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --menu-lesson "${lesson}" "${actor_id}")
            endforeach()
        endforeach()

        add_executable(cold-room-actor-tests tools/cold_room_actor_tests.cpp)
        configure_cpp(cold-room-actor-tests)
        target_link_libraries(cold-room-actor-tests PRIVATE dokodemo-core)
        add_test(NAME game-room-actor COMMAND cold-room-actor-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        add_test(NAME game-actor-commands COMMAND cold-room-actor-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --commands)
        set(DOKODEMO_GAME_EFFECT_TEST_DIR "" CACHE PATH "Optional independently generated motion-effect inputs")
        if(DOKODEMO_GAME_EFFECT_TEST_DIR)
            if(DOKODEMO_GAME_EFFECT_TEST_DIR STREQUAL DOKODEMO_GAME_TEST_MEDIA_DIR)
                message(FATAL_ERROR "Use a separate motion-effect fixture for testing.")
            endif()
            add_test(NAME game-motion-source COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_motion_source.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${DOKODEMO_GAME_EFFECT_TEST_DIR}")
            add_test(NAME game-motion-effects COMMAND cold-room-actor-tests
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --motion-effects "${DOKODEMO_GAME_EFFECT_TEST_DIR}")
        endif()

        add_executable(room-vocabulary-tests tools/room_vocabulary_tests.cpp)
        configure_cpp(room-vocabulary-tests)
        target_link_libraries(room-vocabulary-tests PRIVATE dokodemo-core)
        add_test(NAME game-room-vocabulary COMMAND room-vocabulary-tests "${DOKODEMO_GAME_TEST_MEDIA_DIR}")
        add_executable(reading-editor-tests tools/reading_editor_tests.cpp)
        configure_cpp(reading-editor-tests)
        target_link_libraries(reading-editor-tests PRIVATE dokodemo-core)
        add_test(NAME game-reading-editor COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
            "$<TARGET_FILE:reading-editor-tests>" --title)
        add_executable(room-conversion-history-tests tools/room_conversion_history_tests.cpp)
        configure_cpp(room-conversion-history-tests)
        target_link_libraries(room-conversion-history-tests PRIVATE dokodemo-core)
        add_test(NAME game-word-conversion-history COMMAND room-conversion-history-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile")

        add_test(NAME game-prediction-ring COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_prediction_ring.py")
        add_test(NAME game-word-keyboard-spans COMMAND room-conversion-history-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile" --spans)
        add_test(NAME game-word-mixed-input COMMAND room-conversion-history-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile" --mixed)
        add_test(NAME game-word-phonetic-input COMMAND room-conversion-history-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile" --phonetic)
        add_test(NAME game-word-long-stems COMMAND room-conversion-history-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile" --stems)
        add_test(NAME game-word-connections COMMAND room-conversion-history-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile" --connections)
        add_test(NAME game-word-punctuation COMMAND room-conversion-history-tests
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}/assets/game/post-profile" --punctuation)
        add_test(NAME game-word-long-history COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
            "$<TARGET_FILE:room-conversion-history-tests>" --title)

        add_executable(room-talk-state-tests tools/room_talk_state_tests.cpp tools/room_topic_flag_tests.cpp
            tools/room_friends_tests.cpp tools/room_friends_exchange_tests.cpp tools/room_talk_roster_tests.cpp)
        configure_cpp(room-talk-state-tests)
        target_link_libraries(room-talk-state-tests PRIVATE dokodemo-core)
        add_test(NAME game-room-talk-state COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>")
        add_test(NAME game-roster-history COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>" --roster-history)
        add_test(NAME game-room-talk-roster COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
            "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>" --fallback-all)
        set(actor_id 0)
        foreach(actor IN ITEMS toro robo usagi inu kaeru)
            if(actor_id EQUAL 1 OR actor_id EQUAL 4)
                add_test(NAME game-${actor}-vm-situations COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                    "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>" --vm-situations ${actor_id})
            endif()
            add_test(NAME game-${actor}-roster-sweep COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>" --roster-sweep ${actor_id})
            set_tests_properties(game-${actor}-roster-sweep PROPERTIES LABELS "extended" TIMEOUT 2400)
            add_test(NAME game-${actor}-roster-revisit COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>" --roster-revisit ${actor_id})
            set_tests_properties(game-${actor}-roster-revisit PROPERTIES LABELS "extended" TIMEOUT 1500)
            add_test(NAME game-${actor}-vm-branches COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>" --vm-branches ${actor_id})
            add_test(NAME game-${actor}-scene-jobs COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_activity_paths.py"
                "$<TARGET_FILE:cold-room-actor-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" ${actor_id})
            set(contact_options)
            if(actor_id EQUAL 0)
                list(APPEND contact_options --toro "$<TARGET_FILE:room-contact-tests>")
            endif()
            add_test(NAME game-${actor}-visitor-phone COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_visitor_phone.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${actor_id}" ${contact_options})
            set_tests_properties(game-${actor}-visitor-phone PROPERTIES LABELS "extended" TIMEOUT 1800)
            add_test(NAME game-${actor}-visitor-phone-revise COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_visitor_phone.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${actor_id}" --revise ${contact_options})
            set_tests_properties(game-${actor}-visitor-phone-revise PROPERTIES LABELS "extended" TIMEOUT 1800)
            foreach(route IN ITEMS invitations letters night wake)
                add_test(NAME game-${actor}-room-${route} COMMAND "${Python3_EXECUTABLE}" -B
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_continuity.py"
                    "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                    "${actor_id}" --${route} ${contact_options})
                set_tests_properties(game-${actor}-room-${route} PROPERTIES LABELS "extended" TIMEOUT 3600)
            endforeach()
            add_test(NAME game-${actor}-invitation-answers COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>"
                --invitation "${actor_id}")
            add_test(NAME game-${actor}-sleep-replies COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>"
                --sleep "${actor_id}")
            add_test(NAME game-${actor}-lesson-categories COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>"
                --categories "${actor_id}")
            add_test(NAME game-${actor}-vocabulary-capacity COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>"
                --capacity "${actor_id}")
            add_test(NAME game-${actor}-reading-confirmation COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>"
                --readings "${actor_id}")
            add_test(NAME game-${actor}-reading-resume COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_reading_slots.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}"
                ${contact_options})
            set_tests_properties(game-${actor}-reading-resume PROPERTIES LABELS "extended" TIMEOUT 2450)
            add_test(NAME game-${actor}-rumors COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_rumors.py"
                "$<TARGET_FILE:post-profile-tests>" "$<TARGET_FILE:room-talk-state-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" ${contact_options})
            set_tests_properties(game-${actor}-rumors PROPERTIES LABELS "extended" TIMEOUT 2450)
            add_test(NAME game-${actor}-location-lesson COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_location_lessons.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}"
                ${contact_options})
            set_tests_properties(game-${actor}-location-lesson PROPERTIES LABELS "extended" TIMEOUT 2450 COST 3)
            add_test(NAME game-${actor}-home-offers COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_home_offers.py"
                "$<TARGET_FILE:post-profile-tests>" "$<TARGET_FILE:room-talk-state-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" ${contact_options})
            set_tests_properties(game-${actor}-home-offers PROPERTIES LABELS "extended" TIMEOUT 2450 COST 3)
            add_test(NAME game-${actor}-day-places COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_home_offers.py"
                "$<TARGET_FILE:post-profile-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" --day-places ${contact_options})
            set_tests_properties(game-${actor}-day-places PROPERTIES LABELS "extended" TIMEOUT 2450)
            add_test(NAME game-${actor}-earned-trips COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "$<TARGET_FILE:room-talk-state-tests>" --earned-trips "${actor_id}")
            set_tests_properties(game-${actor}-earned-trips PROPERTIES LABELS "extended" TIMEOUT 900)
            add_test(NAME game-${actor}-trip-series COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "$<TARGET_FILE:room-talk-state-tests>" --trip-series "${actor_id}")
            set_tests_properties(game-${actor}-trip-series PROPERTIES LABELS "extended" TIMEOUT 900)
            add_test(NAME game-${actor}-familiar-trips COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "$<TARGET_FILE:room-talk-state-tests>" --familiar-trips "${actor_id}")
            set_tests_properties(game-${actor}-familiar-trips PROPERTIES LABELS "extended" TIMEOUT 900)
            add_test(NAME game-${actor}-guest-topics COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "$<TARGET_FILE:room-talk-state-tests>" --guest-topics "${actor_id}")
            set_tests_properties(game-${actor}-guest-topics PROPERTIES LABELS "extended" TIMEOUT 900)
            add_test(NAME game-${actor}-travel-periods COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "$<TARGET_FILE:room-talk-state-tests>" --travel-periods "${actor_id}")
            set_tests_properties(game-${actor}-travel-periods PROPERTIES LABELS "extended" TIMEOUT 900 COST 2)
            add_test(NAME game-${actor}-place-revisits COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_home_offers.py"
                "$<TARGET_FILE:post-profile-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" --revisit ${contact_options})
            set_tests_properties(game-${actor}-place-revisits PROPERTIES LABELS "extended" TIMEOUT 7200 COST 30)
            add_test(NAME game-${actor}-friends-menu COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_friends_menu.py"
                "$<TARGET_FILE:post-profile-tests>" "$<TARGET_FILE:room-talk-state-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" ${contact_options})
            set_tests_properties(game-${actor}-friends-menu PROPERTIES LABELS "extended" TIMEOUT 1800)
            add_test(NAME game-${actor}-first-questions COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_friends_menu.py"
                "$<TARGET_FILE:post-profile-tests>" "$<TARGET_FILE:room-talk-state-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" --questions ${contact_options})
            set_tests_properties(game-${actor}-first-questions PROPERTIES LABELS "extended" TIMEOUT 2400 COST 4)
            add_test(NAME game-${actor}-visitors COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_friends_menu.py"
                "$<TARGET_FILE:post-profile-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" --visitors ${contact_options})
            set_tests_properties(game-${actor}-visitors PROPERTIES LABELS "extended" TIMEOUT 3600 COST 8)
            add_test(NAME game-${actor}-guest-lessons COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_friends_menu.py"
                "$<TARGET_FILE:post-profile-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" --lessons ${contact_options})
            set_tests_properties(game-${actor}-guest-lessons PROPERTIES LABELS "extended" TIMEOUT 900)
            add_test(NAME game-${actor}-new-year-contact COMMAND post-profile-tests
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" --new-year-contact "${actor_id}")
            set_tests_properties(game-${actor}-new-year-contact PROPERTIES LABELS "extended" TIMEOUT 900 COST 4)
            add_test(NAME game-${actor}-midnight-contact COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_continuity.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${actor_id}" --midnight-contact ${contact_options})
            set_tests_properties(game-${actor}-midnight-contact PROPERTIES LABELS "extended" TIMEOUT 2500 COST 4)
            add_test(NAME game-${actor}-diary-evening COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_continuity.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${actor_id}" --diary ${contact_options})
            set_tests_properties(game-${actor}-diary-evening PROPERTIES LABELS "extended" TIMEOUT 3600 COST 4)
            add_test(NAME game-${actor}-long-session COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_continuity.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${actor_id}" --long-session ${contact_options})
            set_tests_properties(game-${actor}-long-session PROPERTIES LABELS "extended" TIMEOUT 4800 COST 20)
            add_test(NAME game-${actor}-sustained COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_continuity.py"
                "$<TARGET_FILE:post-profile-tests>" "${DOKODEMO_GAME_TEST_MEDIA_DIR}"
                "${actor_id}" --sustained ${contact_options})
            set_tests_properties(game-${actor}-sustained PROPERTIES LABELS "extended" TIMEOUT 10800 COST 120)
            add_test(NAME game-${actor}-outing-gifts COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_outing_gifts.py"
                "$<TARGET_FILE:post-profile-tests>" "$<TARGET_FILE:room-talk-state-tests>"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "${actor_id}" ${contact_options})
            set_tests_properties(game-${actor}-outing-gifts PROPERTIES LABELS "extended" TIMEOUT 3650 COST 4)
            add_test(NAME game-${actor}-catalog COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>" --catalog "${actor_id}")
            add_test(NAME game-${actor}-answers COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>"
                --fallback-answers "${actor_id}")
            math(EXPR actor_id "${actor_id} + 1")
        endforeach()
        foreach(draws IN ITEMS zero seeded)
            add_test(NAME game-usagi-quiz-${draws} COMMAND "${Python3_EXECUTABLE}" -B
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/test_room_text.py"
                "${DOKODEMO_GAME_TEST_MEDIA_DIR}" "$<TARGET_FILE:room-talk-state-tests>"
                --quiz-answers "${draws}")
            set_tests_properties(game-usagi-quiz-${draws} PROPERTIES LABELS "extended" TIMEOUT 2400 COST 6)
        endforeach()
    endif()

    get_property(windows_tests DIRECTORY PROPERTY TESTS)
    set_property(TEST ${windows_tests} APPEND PROPERTY ENVIRONMENT "DOKODEMO_TEST_AUDIO=null")
endif()
