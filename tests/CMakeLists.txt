add_executable(suns_core_tests
    core_tests.cpp
)
add_executable(suns_galaxy_tests galaxy_tests.cpp)
target_link_libraries(suns_galaxy_tests PRIVATE Suns::Core)
add_test(NAME suns_galaxy_tests COMMAND suns_galaxy_tests)

add_executable(suns_campaign_tests campaign_tests.cpp)
add_executable(suns_colony_workforce_tests colony_workforce_tests.cpp)
target_link_libraries(suns_colony_workforce_tests PRIVATE Suns::Core)
add_test(NAME suns_colony_workforce_tests COMMAND suns_colony_workforce_tests)
add_executable(suns_computer_player_tests computer_player_tests.cpp)
target_link_libraries(suns_computer_player_tests PRIVATE Suns::Core)
add_test(NAME suns_computer_player_tests COMMAND suns_computer_player_tests)
add_executable(suns_computer_military_tests computer_military_tests.cpp)
target_link_libraries(suns_computer_military_tests PRIVATE Suns::Core)
add_test(NAME suns_computer_military_tests COMMAND suns_computer_military_tests)
add_executable(suns_cargo_cache_tests cargo_cache_tests.cpp)
target_link_libraries(suns_cargo_cache_tests PRIVATE Suns::Core)
add_test(NAME suns_cargo_cache_tests COMMAND suns_cargo_cache_tests)
add_executable(suns_hull_tests hull_tests.cpp)
target_link_libraries(suns_hull_tests PRIVATE Suns::Core)
add_test(NAME suns_hull_tests COMMAND suns_hull_tests)
target_link_libraries(suns_campaign_tests PRIVATE Suns::Core)
add_test(NAME suns_campaign_tests COMMAND suns_campaign_tests)
add_executable(suns_native_orbital_tests native_orbital_tests.cpp)
target_link_libraries(suns_native_orbital_tests PRIVATE Suns::Core)
add_test(NAME suns_native_orbital_tests COMMAND suns_native_orbital_tests)
add_executable(suns_native_orbital_start_tests native_orbital_start_tests.cpp)
target_link_libraries(suns_native_orbital_start_tests PRIVATE Suns::Core)
add_test(NAME suns_native_orbital_start_tests COMMAND suns_native_orbital_start_tests)
add_executable(suns_native_orbital_founding_tests native_orbital_founding_tests.cpp)
target_link_libraries(suns_native_orbital_founding_tests PRIVATE Suns::Core)
add_test(NAME suns_native_orbital_founding_tests COMMAND suns_native_orbital_founding_tests)
add_executable(suns_native_orbital_radiation_tests native_orbital_radiation_tests.cpp)
target_link_libraries(suns_native_orbital_radiation_tests PRIVATE Suns::Core)
add_test(NAME suns_native_orbital_radiation_tests COMMAND suns_native_orbital_radiation_tests)
add_executable(suns_native_orbital_support_tests native_orbital_support_tests.cpp)
target_link_libraries(suns_native_orbital_support_tests PRIVATE Suns::Core)
add_test(NAME suns_native_orbital_support_tests COMMAND suns_native_orbital_support_tests)
add_executable(suns_native_orbital_hulls_tests native_orbital_hulls_tests.cpp)
target_link_libraries(suns_native_orbital_hulls_tests PRIVATE Suns::Core)
add_test(NAME suns_native_orbital_hulls_tests COMMAND suns_native_orbital_hulls_tests)
add_executable(suns_native_orbital_defense_tests native_orbital_defense_tests.cpp)
target_link_libraries(suns_native_orbital_defense_tests PRIVATE Suns::Core)
add_test(NAME suns_native_orbital_defense_tests COMMAND suns_native_orbital_defense_tests)

add_executable(suns_route_regression_tests route_regression_tests.cpp)
target_link_libraries(suns_route_regression_tests PRIVATE Suns::Core)
add_test(NAME suns_route_regression_tests COMMAND suns_route_regression_tests)

target_link_libraries(suns_core_tests PRIVATE Suns::Core)

add_test(NAME suns_core_tests COMMAND suns_core_tests)
add_executable(suns_operational_loss_history_tests operational_loss_history_tests.cpp)
target_link_libraries(suns_operational_loss_history_tests PRIVATE Suns::Core)
add_test(NAME suns_operational_loss_history_tests COMMAND suns_operational_loss_history_tests)

add_executable(suns_combat_tests combat_tests.cpp)
add_executable(suns_strategic_operations_tests strategic_operations_tests.cpp)
target_link_libraries(suns_strategic_operations_tests PRIVATE Suns::Core)
add_test(NAME suns_strategic_operations_tests COMMAND suns_strategic_operations_tests)
target_link_libraries(suns_combat_tests PRIVATE Suns::Core)
add_test(NAME suns_combat_tests COMMAND suns_combat_tests)

add_executable(suns_terraforming_tests terraforming_tests.cpp)
add_executable(suns_equipment_tests equipment_tests.cpp)
target_link_libraries(suns_equipment_tests PRIVATE Suns::Core)
add_test(NAME suns_equipment_tests COMMAND suns_equipment_tests)
target_link_libraries(suns_terraforming_tests PRIVATE Suns::Core)
add_test(NAME suns_terraforming_tests COMMAND suns_terraforming_tests)

add_executable(suns_wormhole_tests wormhole_tests.cpp)
target_link_libraries(suns_wormhole_tests PRIVATE Suns::Core)
add_test(NAME suns_wormhole_tests COMMAND suns_wormhole_tests)

add_executable(suns_radiation_tests
    radiation_tests.cpp
)

target_link_libraries(suns_radiation_tests PRIVATE Suns::Core)

add_test(NAME suns_radiation_tests COMMAND suns_radiation_tests)

add_executable(suns_cargo_tests
    cargo_tests.cpp
)

target_link_libraries(suns_cargo_tests PRIVATE Suns::Core)

add_test(NAME suns_cargo_tests COMMAND suns_cargo_tests)

add_executable(suns_ground_invasion_tests
    ground_invasion_tests.cpp
)

target_link_libraries(suns_ground_invasion_tests PRIVATE Suns::Core)

add_test(NAME suns_ground_invasion_tests COMMAND suns_ground_invasion_tests)

add_executable(suns_route_program_tests
    route_program_tests.cpp
)

target_link_libraries(suns_route_program_tests PRIVATE Suns::Core)

add_test(NAME suns_route_program_tests COMMAND suns_route_program_tests)

add_executable(suns_mineral_economy_tests
    mineral_economy_tests.cpp
)

target_link_libraries(suns_mineral_economy_tests PRIVATE Suns::Core)

add_test(NAME suns_mineral_economy_tests COMMAND suns_mineral_economy_tests)


add_executable(suns_communications_tests
    communications_tests.cpp
)

target_link_libraries(suns_communications_tests PRIVATE Suns::Core)

add_test(NAME suns_communications_tests COMMAND suns_communications_tests)

add_executable(suns_player_knowledge_tests
    player_knowledge_tests.cpp
)

target_link_libraries(suns_player_knowledge_tests PRIVATE Suns::Core)

add_test(NAME suns_player_knowledge_tests COMMAND suns_player_knowledge_tests)

add_executable(suns_propulsion_tests
    propulsion_tests.cpp
)

target_link_libraries(suns_propulsion_tests PRIVATE Suns::Core)

add_test(NAME suns_propulsion_tests COMMAND suns_propulsion_tests)

add_executable(suns_arrival_actions_tests
    arrival_actions_tests.cpp
)

target_link_libraries(suns_arrival_actions_tests PRIVATE Suns::Core)

add_test(NAME suns_arrival_actions_tests COMMAND suns_arrival_actions_tests)

add_executable(suns_logistics_tests
    logistics_tests.cpp
)

target_link_libraries(suns_logistics_tests PRIVATE Suns::Core)

add_test(NAME suns_logistics_tests COMMAND suns_logistics_tests)

add_executable(suns_waypoint_program_tests
    waypoint_program_tests.cpp
)

target_link_libraries(suns_waypoint_program_tests PRIVATE Suns::Core)

add_test(NAME suns_waypoint_program_tests COMMAND suns_waypoint_program_tests)

add_executable(suns_ship_designer_tests
    ship_designer_tests.cpp
)

target_link_libraries(suns_ship_designer_tests PRIVATE Suns::Core)

add_test(NAME suns_ship_designer_tests COMMAND suns_ship_designer_tests)

add_executable(suns_research_tests
    research_tests.cpp
)

target_link_libraries(suns_research_tests PRIVATE Suns::Core)

add_test(NAME suns_research_tests COMMAND suns_research_tests)

add_executable(suns_remote_mining_tests
    remote_mining_tests.cpp
)

target_link_libraries(suns_remote_mining_tests PRIVATE Suns::Core)

add_test(NAME suns_remote_mining_tests COMMAND suns_remote_mining_tests)
add_executable(suns_native_remote_mining_tests native_remote_mining_tests.cpp)
target_link_libraries(suns_native_remote_mining_tests PRIVATE Suns::Core)
add_test(NAME suns_native_remote_mining_tests COMMAND suns_native_remote_mining_tests)

add_executable(suns_fleet_management_tests
    fleet_management_tests.cpp
)

target_link_libraries(suns_fleet_management_tests PRIVATE Suns::Core)

add_test(NAME suns_fleet_management_tests COMMAND suns_fleet_management_tests)

add_executable(suns_fleet_planning_tests fleet_planning_tests.cpp)
target_link_libraries(suns_fleet_planning_tests PRIVATE Suns::Core)
add_test(NAME suns_fleet_planning_tests COMMAND suns_fleet_planning_tests)

add_executable(suns_moving_fleet_target_tests
    moving_fleet_target_tests.cpp
)

target_link_libraries(suns_moving_fleet_target_tests PRIVATE Suns::Core)

add_test(NAME suns_moving_fleet_target_tests COMMAND suns_moving_fleet_target_tests)

add_executable(suns_interception_tests
    interception_tests.cpp
)

target_link_libraries(suns_interception_tests PRIVATE Suns::Core)

add_test(NAME suns_interception_tests COMMAND suns_interception_tests)

add_executable(suns_production_queue_tests
    production_queue_tests.cpp
)

target_link_libraries(suns_production_queue_tests PRIVATE Suns::Core)

add_test(NAME suns_production_queue_tests COMMAND suns_production_queue_tests)

add_executable(suns_orbital_station_tests
    orbital_station_tests.cpp
)

target_link_libraries(suns_orbital_station_tests PRIVATE Suns::Core)

add_test(NAME suns_orbital_station_tests COMMAND suns_orbital_station_tests)

add_executable(suns_history_tests
    history_tests.cpp
)

target_link_libraries(suns_history_tests PRIVATE Suns::Core)

add_test(NAME suns_history_tests COMMAND suns_history_tests)

add_executable(suns_race_profile_tests
    race_profile_tests.cpp
)

target_link_libraries(suns_race_profile_tests PRIVATE Suns::Core)

add_test(NAME suns_race_profile_tests COMMAND suns_race_profile_tests)

add_executable(suns_variable_star_tests
    variable_star_tests.cpp
)

target_link_libraries(suns_variable_star_tests PRIVATE Suns::Core)

add_test(NAME suns_variable_star_tests COMMAND suns_variable_star_tests)

add_executable(suns_precursor_artifact_tests
    precursor_artifact_tests.cpp
)

target_link_libraries(suns_precursor_artifact_tests PRIVATE Suns::Core)

add_test(NAME suns_precursor_artifact_tests COMMAND suns_precursor_artifact_tests)

add_executable(suns_fleet_recycling_tests fleet_recycling_tests.cpp)
target_link_libraries(suns_fleet_recycling_tests PRIVATE Suns::Core)
add_test(NAME suns_fleet_recycling_tests COMMAND suns_fleet_recycling_tests)

if(SUNS_BUILD_APP)
    add_executable(suns_cargo_cache_editor_tests cargo_cache_editor_tests.cpp)
    target_link_libraries(suns_cargo_cache_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_cargo_cache_editor_tests COMMAND suns_cargo_cache_editor_tests)
    set_tests_properties(suns_cargo_cache_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_native_orbital_history_editor_tests native_orbital_history_editor_tests.cpp)
    target_link_libraries(suns_native_orbital_history_editor_tests PRIVATE suns_app_ui)
    target_compile_definitions(suns_native_orbital_history_editor_tests PRIVATE SUNS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME suns_native_orbital_history_editor_tests COMMAND suns_native_orbital_history_editor_tests)
    set_tests_properties(suns_native_orbital_history_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_native_orbital_save_tests native_orbital_save_tests.cpp)
    target_link_libraries(suns_native_orbital_save_tests PRIVATE suns_app_ui)
    target_compile_definitions(suns_native_orbital_save_tests PRIVATE SUNS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME suns_native_orbital_save_tests COMMAND suns_native_orbital_save_tests)
    add_executable(suns_native_orbital_support_save_tests native_orbital_support_save_tests.cpp)
    target_link_libraries(suns_native_orbital_support_save_tests PRIVATE suns_app_ui)
    target_compile_definitions(suns_native_orbital_support_save_tests PRIVATE SUNS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME suns_native_orbital_support_save_tests COMMAND suns_native_orbital_support_save_tests)
    add_executable(suns_native_orbital_campaign_tests native_orbital_campaign_tests.cpp)
    target_link_libraries(suns_native_orbital_campaign_tests PRIVATE suns_app_ui)
    add_test(NAME suns_native_orbital_campaign_tests COMMAND suns_native_orbital_campaign_tests)
    add_executable(suns_sensor_array_save_tests sensor_array_save_tests.cpp)
    target_link_libraries(suns_sensor_array_save_tests PRIVATE suns_app_ui)
    add_test(NAME suns_sensor_array_save_tests COMMAND suns_sensor_array_save_tests)
    add_executable(suns_drifting_object_save_tests drifting_object_save_tests.cpp)
    target_link_libraries(suns_drifting_object_save_tests PRIVATE suns_app_ui)
    add_test(NAME suns_drifting_object_save_tests COMMAND suns_drifting_object_save_tests)
    add_executable(suns_native_orbital_hulls_save_tests native_orbital_hulls_save_tests.cpp)
    target_link_libraries(suns_native_orbital_hulls_save_tests PRIVATE suns_app_ui)
    target_compile_definitions(suns_native_orbital_hulls_save_tests PRIVATE SUNS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME suns_native_orbital_hulls_save_tests COMMAND suns_native_orbital_hulls_save_tests)
    set_tests_properties(suns_native_orbital_hulls_save_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_native_orbital_review_editor_tests native_orbital_review_editor_tests.cpp)
    target_link_libraries(suns_native_orbital_review_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_native_orbital_review_editor_tests COMMAND suns_native_orbital_review_editor_tests)
    set_tests_properties(suns_native_orbital_review_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_scanner_coverage_tests scanner_coverage_tests.cpp)
    target_link_libraries(suns_scanner_coverage_tests PRIVATE suns_app_ui)
    add_test(NAME suns_scanner_coverage_tests COMMAND suns_scanner_coverage_tests)
    set_tests_properties(suns_scanner_coverage_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_remote_mining_editor_tests remote_mining_editor_tests.cpp)
    target_link_libraries(suns_remote_mining_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_remote_mining_editor_tests COMMAND suns_remote_mining_editor_tests)
    set_tests_properties(suns_remote_mining_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_fleet_planning_editor_tests fleet_planning_editor_tests.cpp)
    target_link_libraries(suns_fleet_planning_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_fleet_planning_editor_tests COMMAND suns_fleet_planning_editor_tests)
    set_tests_properties(suns_fleet_planning_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_race_file_tests race_file_tests.cpp)
    target_link_libraries(suns_race_file_tests PRIVATE suns_app_ui)
    add_test(NAME suns_race_file_tests COMMAND suns_race_file_tests)
    add_executable(suns_race_setup_editor_tests race_setup_editor_tests.cpp)
    target_link_libraries(suns_race_setup_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_race_setup_editor_tests COMMAND suns_race_setup_editor_tests)
    set_tests_properties(suns_race_setup_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_computer_controller_editor_tests computer_controller_editor_tests.cpp)
    target_link_libraries(suns_computer_controller_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_computer_controller_editor_tests COMMAND suns_computer_controller_editor_tests)
    set_tests_properties(suns_computer_controller_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_tool_windows_tests tool_windows_tests.cpp)
    find_package(Threads REQUIRED)
    foreach(perf_suite order_refresh research_visibility event_driven_tool_refresh communication_query_scope simple_route_estimate simple_production_estimate)
        add_executable(suns_${perf_suite}_tests ${perf_suite}_tests.cpp)
        target_link_libraries(suns_${perf_suite}_tests PRIVATE suns_app_ui)
        add_test(NAME suns_${perf_suite}_tests COMMAND suns_${perf_suite}_tests)
        set_tests_properties(suns_${perf_suite}_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    endforeach()
    target_link_libraries(suns_communication_query_scope_tests PRIVATE Threads::Threads)
    target_link_libraries(suns_tool_windows_tests PRIVATE suns_app_ui)
    add_test(NAME suns_tool_windows_tests COMMAND suns_tool_windows_tests)
    set_tests_properties(suns_tool_windows_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 25)
    add_executable(suns_ship_designer_live_access_tests ship_designer_live_access_tests.cpp)
    target_link_libraries(suns_ship_designer_live_access_tests PRIVATE suns_app_ui)
    add_test(NAME suns_ship_designer_live_access_tests COMMAND suns_ship_designer_live_access_tests)
    set_tests_properties(suns_ship_designer_live_access_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_combat_editor_tests combat_editor_tests.cpp)
    add_executable(suns_strategic_operations_editor_tests strategic_operations_editor_tests.cpp)
    target_link_libraries(suns_strategic_operations_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_strategic_operations_editor_tests COMMAND suns_strategic_operations_editor_tests)
    set_tests_properties(suns_strategic_operations_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 25)
    target_link_libraries(suns_combat_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_combat_editor_tests COMMAND suns_combat_editor_tests)
    set_tests_properties(suns_combat_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 25)
    add_executable(suns_colony_workspace_tests colony_workspace_tests.cpp)
    target_link_libraries(suns_colony_workspace_tests PRIVATE suns_app_ui)
    add_test(NAME suns_colony_workspace_tests COMMAND suns_colony_workspace_tests)
    set_tests_properties(suns_colony_workspace_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 25)
    add_executable(suns_fleet_summary_editor_tests fleet_summary_editor_tests.cpp)
    target_link_libraries(suns_fleet_summary_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_fleet_summary_editor_tests COMMAND suns_fleet_summary_editor_tests)
    set_tests_properties(suns_fleet_summary_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(suns_map_selection_tests map_selection_tests.cpp)
    target_link_libraries(suns_map_selection_tests PRIVATE suns_app_ui)
    add_test(NAME suns_map_selection_tests COMMAND suns_map_selection_tests)
    set_tests_properties(suns_map_selection_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(suns_fleet_operations_editor_tests fleet_operations_editor_tests.cpp)
    target_link_libraries(suns_fleet_operations_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_fleet_operations_editor_tests COMMAND suns_fleet_operations_editor_tests)
    set_tests_properties(suns_fleet_operations_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(suns_propulsion_editor_tests propulsion_editor_tests.cpp)
    target_link_libraries(suns_propulsion_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_propulsion_editor_tests COMMAND suns_propulsion_editor_tests)
    set_tests_properties(suns_propulsion_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
    add_executable(suns_unknown_objects_editor_tests unknown_objects_editor_tests.cpp)
    add_executable(suns_stargate_specialist_editor_tests stargate_specialist_editor_tests.cpp)
    add_executable(suns_deep_space_editor_tests deep_space_editor_tests.cpp)
    target_link_libraries(suns_deep_space_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_deep_space_editor_tests COMMAND suns_deep_space_editor_tests)
    set_tests_properties(suns_deep_space_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    target_link_libraries(suns_stargate_specialist_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_stargate_specialist_editor_tests COMMAND suns_stargate_specialist_editor_tests)
    set_tests_properties(suns_stargate_specialist_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(suns_interstellar_medium_editor_tests interstellar_medium_editor_tests.cpp)
    target_link_libraries(suns_interstellar_medium_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_interstellar_medium_editor_tests COMMAND suns_interstellar_medium_editor_tests)
    set_tests_properties(suns_interstellar_medium_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    target_link_libraries(suns_unknown_objects_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_unknown_objects_editor_tests COMMAND suns_unknown_objects_editor_tests)
    set_tests_properties(suns_unknown_objects_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(suns_wormhole_editor_tests wormhole_editor_tests.cpp)
    target_link_libraries(suns_wormhole_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_wormhole_editor_tests COMMAND suns_wormhole_editor_tests)
    set_tests_properties(suns_wormhole_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
    add_executable(suns_save_game_tests save_game_tests.cpp)
    target_link_libraries(suns_save_game_tests PRIVATE suns_turn_exchange)
    add_test(NAME suns_save_game_tests COMMAND suns_save_game_tests)
    add_executable(suns_workforce_save_tests workforce_save_tests.cpp)
    target_link_libraries(suns_workforce_save_tests PRIVATE suns_app_ui)
    add_test(NAME suns_workforce_save_tests COMMAND suns_workforce_save_tests)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_route_editor_tests route_editor_tests.cpp)
    target_link_libraries(suns_route_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_route_editor_tests COMMAND suns_route_editor_tests)
    set_tests_properties(suns_route_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_production_editor_tests production_editor_tests.cpp)
    target_link_libraries(suns_production_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_production_editor_tests COMMAND suns_production_editor_tests)
    set_tests_properties(suns_production_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
    add_executable(suns_ship_fitting_layout_tests ship_fitting_layout_tests.cpp)
    target_link_libraries(suns_ship_fitting_layout_tests PRIVATE suns_app_ui)
    add_test(NAME suns_ship_fitting_layout_tests COMMAND suns_ship_fitting_layout_tests)
    set_tests_properties(suns_ship_fitting_layout_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
    add_executable(suns_station_details_tests station_details_tests.cpp)
    target_link_libraries(suns_station_details_tests PRIVATE suns_app_ui)
    add_test(NAME suns_station_details_tests COMMAND suns_station_details_tests)
    set_tests_properties(suns_station_details_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
    add_executable(suns_fleet_recycling_editor_tests fleet_recycling_editor_tests.cpp)
    target_link_libraries(suns_fleet_recycling_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_fleet_recycling_editor_tests COMMAND suns_fleet_recycling_editor_tests)
    set_tests_properties(suns_fleet_recycling_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(suns_technology_catalog_tests technology_catalog_tests.cpp)
    target_link_libraries(suns_technology_catalog_tests PRIVATE suns_app_ui)
    add_test(NAME suns_technology_catalog_tests COMMAND suns_technology_catalog_tests)
    set_tests_properties(suns_technology_catalog_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_cargo_editor_tests cargo_editor_tests.cpp)
    target_link_libraries(suns_cargo_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_cargo_editor_tests COMMAND suns_cargo_editor_tests)
    set_tests_properties(suns_cargo_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
    # Manual timings have no portable pass/fail latency threshold.
    add_executable(suns_ui_performance_probe EXCLUDE_FROM_ALL ui_performance_probe.cpp)
    target_link_libraries(suns_ui_performance_probe PRIVATE suns_app_ui)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_fleet_management_editor_tests fleet_management_editor_tests.cpp)
    target_link_libraries(suns_fleet_management_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_fleet_management_editor_tests COMMAND suns_fleet_management_editor_tests)
    set_tests_properties(suns_fleet_management_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 20)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_multiplayer_tests multiplayer_tests.cpp)
    target_link_libraries(suns_multiplayer_tests PRIVATE suns_app_ui)
    add_test(NAME suns_multiplayer_tests COMMAND suns_multiplayer_tests)
    set_tests_properties(suns_multiplayer_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 30)
endif()

add_executable(suns_scanner_tests scanner_tests.cpp)
target_link_libraries(suns_scanner_tests PRIVATE Suns::Core)
add_test(NAME suns_scanner_tests COMMAND suns_scanner_tests)

add_executable(suns_station_defense_tests station_defense_tests.cpp)
target_link_libraries(suns_station_defense_tests PRIVATE Suns::Core)
add_test(NAME suns_station_defense_tests COMMAND suns_station_defense_tests)

add_executable(suns_reconnaissance_tests reconnaissance_tests.cpp)
target_link_libraries(suns_reconnaissance_tests PRIVATE Suns::Core)
add_test(NAME suns_reconnaissance_tests COMMAND suns_reconnaissance_tests)

add_executable(suns_colony_development_tests colony_development_tests.cpp)
target_link_libraries(suns_colony_development_tests PRIVATE Suns::Core)
add_test(NAME suns_colony_development_tests COMMAND suns_colony_development_tests)

if(SUNS_BUILD_APP)
    add_executable(suns_colony_template_editor_tests colony_template_editor_tests.cpp)
    target_link_libraries(suns_colony_template_editor_tests PRIVATE suns_app_ui)
    target_compile_definitions(suns_colony_template_editor_tests PRIVATE SUNS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    add_test(NAME suns_colony_template_editor_tests COMMAND suns_colony_template_editor_tests)
    set_tests_properties(suns_colony_template_editor_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

add_executable(suns_emission_interception_tests emission_interception_tests.cpp)
target_link_libraries(suns_emission_interception_tests PRIVATE Suns::Core)
add_test(NAME suns_emission_interception_tests COMMAND suns_emission_interception_tests)

add_executable(suns_planetary_recovery_tests planetary_recovery_tests.cpp)
target_link_libraries(suns_planetary_recovery_tests PRIVATE Suns::Core)
add_test(NAME suns_planetary_recovery_tests COMMAND suns_planetary_recovery_tests)
add_executable(suns_planetary_contamination_tests planetary_contamination_tests.cpp)
target_link_libraries(suns_planetary_contamination_tests PRIVATE Suns::Core)
add_test(NAME suns_planetary_contamination_tests COMMAND suns_planetary_contamination_tests)
add_executable(suns_planetary_aftermath_tests planetary_aftermath_tests.cpp)
target_link_libraries(suns_planetary_aftermath_tests PRIVATE Suns::Core)
add_test(NAME suns_planetary_aftermath_tests COMMAND suns_planetary_aftermath_tests)
add_executable(suns_unknown_objects_tests unknown_objects_tests.cpp)
add_executable(suns_drifting_objects_tests drifting_objects_tests.cpp)
target_link_libraries(suns_drifting_objects_tests PRIVATE Suns::Core)
add_test(NAME suns_drifting_objects_tests COMMAND suns_drifting_objects_tests)

add_executable(suns_rogue_planetoid_tests rogue_planetoid_tests.cpp)
target_link_libraries(suns_rogue_planetoid_tests PRIVATE Suns::Core)
add_test(NAME suns_rogue_planetoid_tests COMMAND suns_rogue_planetoid_tests)

add_executable(suns_atmospheric_regulator_tests atmospheric_regulator_tests.cpp)
target_link_libraries(suns_atmospheric_regulator_tests PRIVATE Suns::Core)
add_test(NAME suns_atmospheric_regulator_tests COMMAND suns_atmospheric_regulator_tests)

add_executable(suns_megaproject_tests megaproject_tests.cpp)
target_link_libraries(suns_megaproject_tests PRIVATE Suns::Core)
add_test(NAME suns_megaproject_tests COMMAND suns_megaproject_tests)

if(TARGET suns_app_ui)
    add_executable(suns_atmospheric_regulator_editor_tests atmospheric_regulator_editor_tests.cpp)
    target_link_libraries(suns_atmospheric_regulator_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_atmospheric_regulator_editor_tests COMMAND suns_atmospheric_regulator_editor_tests)
    set_tests_properties(suns_atmospheric_regulator_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

if(TARGET suns_app_ui)
    add_executable(suns_megaproject_editor_tests megaproject_editor_tests.cpp)
    target_link_libraries(suns_megaproject_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_megaproject_editor_tests COMMAND suns_megaproject_editor_tests)
    set_tests_properties(suns_megaproject_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

if(TARGET suns_app_ui)
    add_executable(suns_rogue_planetoid_editor_tests rogue_planetoid_editor_tests.cpp)
    target_link_libraries(suns_rogue_planetoid_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_rogue_planetoid_editor_tests COMMAND suns_rogue_planetoid_editor_tests)
    set_tests_properties(suns_rogue_planetoid_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()
add_executable(suns_stargate_specialist_tests stargate_specialist_tests.cpp)
add_executable(suns_deep_space_tests deep_space_tests.cpp)
target_link_libraries(suns_deep_space_tests PRIVATE Suns::Core)
add_test(NAME suns_deep_space_tests COMMAND suns_deep_space_tests)
target_link_libraries(suns_stargate_specialist_tests PRIVATE Suns::Core)
add_test(NAME suns_stargate_specialist_tests COMMAND suns_stargate_specialist_tests)
add_executable(suns_interstellar_medium_tests interstellar_medium_tests.cpp)
target_link_libraries(suns_interstellar_medium_tests PRIVATE Suns::Core)
add_test(NAME suns_interstellar_medium_tests COMMAND suns_interstellar_medium_tests)
target_link_libraries(suns_unknown_objects_tests PRIVATE Suns::Core)
add_test(NAME suns_unknown_objects_tests COMMAND suns_unknown_objects_tests)

add_executable(suns_audit_regression_tests audit_regression_tests.cpp)
target_link_libraries(suns_audit_regression_tests PRIVATE Suns::Core)
add_test(NAME suns_audit_regression_tests COMMAND suns_audit_regression_tests)

add_executable(suns_mobile_base_tests mobile_base_tests.cpp)
target_link_libraries(suns_mobile_base_tests PRIVATE Suns::Core)
add_test(NAME suns_mobile_base_tests COMMAND suns_mobile_base_tests)

if(SUNS_BUILD_APP)
    add_executable(suns_mobile_base_editor_tests mobile_base_editor_tests.cpp)
    target_link_libraries(suns_mobile_base_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_mobile_base_editor_tests COMMAND suns_mobile_base_editor_tests)
    set_tests_properties(suns_mobile_base_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

add_executable(suns_planetary_engineering_tests planetary_engineering_tests.cpp)
target_link_libraries(suns_planetary_engineering_tests PRIVATE Suns::Core)
add_test(NAME suns_planetary_engineering_tests COMMAND suns_planetary_engineering_tests)
add_executable(suns_climate_stabilizer_tests climate_stabilizer_tests.cpp)
target_link_libraries(suns_climate_stabilizer_tests PRIVATE Suns::Core)
add_test(NAME suns_climate_stabilizer_tests COMMAND suns_climate_stabilizer_tests)

if(SUNS_BUILD_APP)
    add_executable(suns_planetary_engineering_editor_tests planetary_engineering_editor_tests.cpp)
    add_executable(suns_climate_stabilizer_save_tests climate_stabilizer_save_tests.cpp)
    target_link_libraries(suns_climate_stabilizer_save_tests PRIVATE suns_app_ui)
    add_test(NAME suns_climate_stabilizer_save_tests COMMAND suns_climate_stabilizer_save_tests)
    add_executable(suns_climate_stabilizer_editor_tests climate_stabilizer_editor_tests.cpp)
    target_link_libraries(suns_climate_stabilizer_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_climate_stabilizer_editor_tests COMMAND suns_climate_stabilizer_editor_tests)
    set_tests_properties(suns_climate_stabilizer_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    target_link_libraries(suns_planetary_engineering_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_planetary_engineering_editor_tests COMMAND suns_planetary_engineering_editor_tests)
    add_test(NAME suns_engineering_start_forecast_tests COMMAND suns_planetary_engineering_editor_tests --start-forecast)
    add_test(NAME suns_engineering_research_forecast_tests COMMAND suns_planetary_engineering_editor_tests --research-forecast)
    set_tests_properties(suns_planetary_engineering_editor_tests suns_engineering_start_forecast_tests
        suns_engineering_research_forecast_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

add_executable(suns_orbital_habitats_tests orbital_habitats_tests.cpp)
target_link_libraries(suns_orbital_habitats_tests PRIVATE Suns::Core)
add_test(NAME suns_orbital_habitats_tests COMMAND suns_orbital_habitats_tests)
if(SUNS_BUILD_APP)
    add_executable(suns_orbital_habitats_editor_tests orbital_habitats_editor_tests.cpp)
    target_link_libraries(suns_orbital_habitats_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_orbital_habitats_editor_tests COMMAND suns_orbital_habitats_editor_tests)
    set_tests_properties(suns_orbital_habitats_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

# These suites use assert, including some operations inside its expressions.
add_executable(suns_science_samples_tests science_samples_tests.cpp)
target_link_libraries(suns_science_samples_tests PRIVATE Suns::Core)
add_test(NAME suns_science_samples_tests COMMAND suns_science_samples_tests)
add_executable(suns_exotic_materials_tests exotic_materials_tests.cpp)
target_link_libraries(suns_exotic_materials_tests PRIVATE Suns::Core)
add_test(NAME suns_exotic_materials_tests COMMAND suns_exotic_materials_tests)
if(SUNS_BUILD_APP)
    add_executable(suns_science_samples_editor_tests science_samples_editor_tests.cpp)
    target_link_libraries(suns_science_samples_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_science_samples_editor_tests COMMAND suns_science_samples_editor_tests)
    set_tests_properties(suns_science_samples_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_exotic_materials_editor_tests exotic_materials_editor_tests.cpp)
    target_link_libraries(suns_exotic_materials_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_exotic_materials_editor_tests COMMAND suns_exotic_materials_editor_tests)
    set_tests_properties(suns_exotic_materials_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

# Keep checks active for Release/RelWithDebInfo as well as Debug.
get_property(suns_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(suns_test_target IN LISTS suns_test_targets)
    if(MSVC)
        target_compile_options(${suns_test_target} PRIVATE /UNDEBUG)
    else()
        target_compile_options(${suns_test_target} PRIVATE -UNDEBUG)
    endif()
endforeach()

add_executable(suns_survey_probes_tests survey_probes_tests.cpp)
target_link_libraries(suns_survey_probes_tests PRIVATE Suns::Core)
add_test(NAME suns_survey_probes_tests COMMAND suns_survey_probes_tests)
add_executable(suns_survey_probes_editor_tests survey_probes_editor_tests.cpp)
target_link_libraries(suns_survey_probes_editor_tests PRIVATE suns_app_ui)
add_test(NAME suns_survey_probes_editor_tests COMMAND suns_survey_probes_editor_tests)
set_tests_properties(suns_survey_probes_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(suns_survey_probes_tests PRIVATE -UNDEBUG)
    target_compile_options(suns_survey_probes_editor_tests PRIVATE -UNDEBUG)
endif()

add_executable(suns_intergalactic_visitors_tests intergalactic_visitors_tests.cpp)
target_link_libraries(suns_intergalactic_visitors_tests PRIVATE Suns::Core)
add_test(NAME suns_intergalactic_visitors_tests COMMAND suns_intergalactic_visitors_tests)
add_executable(suns_intergalactic_visitors_editor_tests intergalactic_visitors_editor_tests.cpp)
target_link_libraries(suns_intergalactic_visitors_editor_tests PRIVATE suns_app_ui)
target_compile_definitions(suns_intergalactic_visitors_editor_tests PRIVATE SUNS_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME suns_intergalactic_visitors_editor_tests COMMAND suns_intergalactic_visitors_editor_tests)
set_tests_properties(suns_intergalactic_visitors_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(suns_intergalactic_visitors_tests PRIVATE -UNDEBUG)
    target_compile_options(suns_intergalactic_visitors_editor_tests PRIVATE -UNDEBUG)
endif()

add_executable(suns_orbital_base_tests orbital_base_tests.cpp)
target_link_libraries(suns_orbital_base_tests PRIVATE Suns::Core)
add_test(NAME suns_orbital_base_tests COMMAND suns_orbital_base_tests)
if(SUNS_BUILD_APP)
    add_executable(suns_orbital_base_editor_tests orbital_base_editor_tests.cpp)
    target_link_libraries(suns_orbital_base_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_orbital_base_editor_tests COMMAND suns_orbital_base_editor_tests)
    set_tests_properties(suns_orbital_base_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(suns_orbital_base_save_tests orbital_base_save_tests.cpp)
    target_link_libraries(suns_orbital_base_save_tests PRIVATE suns_app_ui)
    add_test(NAME suns_orbital_base_save_tests COMMAND suns_orbital_base_save_tests)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_audit_correction_tests audit_correction_tests.cpp)
    target_link_libraries(suns_audit_correction_tests PRIVATE suns_app_ui)
    add_test(NAME suns_audit_correction_tests COMMAND suns_audit_correction_tests)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_audit_ui_correction_tests audit_ui_correction_tests.cpp)
    target_link_libraries(suns_audit_ui_correction_tests PRIVATE suns_app_ui)
    add_test(NAME suns_audit_ui_correction_tests COMMAND suns_audit_ui_correction_tests)
    set_tests_properties(suns_audit_ui_correction_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

add_executable(suns_transport_lines_tests transport_lines_tests.cpp)
target_link_libraries(suns_transport_lines_tests PRIVATE Suns::Core)
add_test(NAME suns_transport_lines_tests COMMAND suns_transport_lines_tests)
if(SUNS_BUILD_APP)
    add_executable(suns_transport_lines_editor_tests transport_lines_editor_tests.cpp)
    target_link_libraries(suns_transport_lines_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_transport_lines_editor_tests COMMAND suns_transport_lines_editor_tests)
    set_tests_properties(suns_transport_lines_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_mineral_stock_tests mineral_stock_tests.cpp)
    target_link_libraries(suns_mineral_stock_tests PRIVATE suns_app_ui)
    add_test(NAME suns_mineral_stock_tests COMMAND suns_mineral_stock_tests)
    set_tests_properties(suns_mineral_stock_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(suns_economy_rebalance_tests economy_rebalance_tests.cpp)
target_link_libraries(suns_economy_rebalance_tests PRIVATE Suns::Core)
add_test(NAME suns_economy_rebalance_tests COMMAND suns_economy_rebalance_tests)

if(SUNS_BUILD_APP)
    add_executable(suns_economy_editor_tests economy_editor_tests.cpp)
    target_link_libraries(suns_economy_editor_tests PRIVATE suns_app_ui)
    target_compile_definitions(suns_economy_editor_tests PRIVATE SUNS_TEST_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    add_test(NAME suns_economy_editor_tests COMMAND suns_economy_editor_tests)
    set_tests_properties(suns_economy_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(SUNS_BUILD_APP)
    add_executable(suns_game_session_tests game_session_tests.cpp)
    target_link_libraries(suns_game_session_tests PRIVATE suns_app_ui)
    add_test(NAME suns_game_session_tests COMMAND suns_game_session_tests)
    set_tests_properties(suns_game_session_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endif()

add_executable(suns_mini3_core_tests mini3_core_tests.cpp)
target_link_libraries(suns_mini3_core_tests PRIVATE Suns::Core)
add_test(NAME suns_mini3_core_tests COMMAND suns_mini3_core_tests)
if(TARGET suns_app_ui)
    add_executable(suns_mini3_editor_tests mini3_editor_tests.cpp)
    target_link_libraries(suns_mini3_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_mini3_editor_tests COMMAND suns_mini3_editor_tests)
    set_tests_properties(suns_mini3_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

if(TARGET suns_app_ui)
    add_executable(suns_mini4_editor_tests mini4_editor_tests.cpp)
    target_link_libraries(suns_mini4_editor_tests PRIVATE suns_app_ui)
    add_test(NAME suns_mini4_editor_tests COMMAND suns_mini4_editor_tests)
    set_tests_properties(suns_mini4_editor_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

if(SUNS_BUILD_NETWORK)
    add_executable(suns_network_host_tests network_host_tests.cpp)
    target_link_libraries(suns_network_host_tests PRIVATE suns_network_host suns_network_client)
    if(TARGET suns_app_ui)
        target_link_libraries(suns_network_host_tests PRIVATE suns_app_ui)
    endif()
    add_dependencies(suns_network_host_tests suns-host)
    add_test(NAME suns_network_host_tests COMMAND suns_network_host_tests $<TARGET_FILE:suns-host>)
    set_tests_properties(suns_network_host_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
endif()
