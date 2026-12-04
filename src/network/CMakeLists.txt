add_library(suns_network_client STATIC network_client.cpp network_client.hpp)
target_include_directories(suns_network_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(suns_network_client PUBLIC suns_turn_exchange Qt6::Network)

add_library(suns_network_host STATIC host_campaign.cpp host_server.cpp)
target_include_directories(suns_network_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(suns_network_host PUBLIC suns_turn_exchange Qt6::Network)

add_executable(suns-host main.cpp)
target_link_libraries(suns-host PRIVATE suns_network_host)
set_target_properties(suns-host PROPERTIES INSTALL_RPATH_USE_LINK_PATH TRUE)
include(GNUInstallDirs)
install(TARGETS suns-host RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
