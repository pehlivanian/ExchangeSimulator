set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)

# Order book tests
add_executable(tests tests.cpp)
target_link_libraries(tests GTest::gtest GTest::gtest_main pthread)

# Passive fills unit test
add_executable(test_passive_fills_unit test_passive_fills_unit.cpp)
target_link_libraries(test_passive_fills_unit Boost::filesystem pthread)

# Message parsing unit tests
add_executable(test_messages test_messages.cpp)
target_link_libraries(test_messages GTest::gtest GTest::gtest_main Boost::filesystem pthread)

# Exchange server unit tests (LIVE mode logic)
add_executable(test_exchange_server test_exchange_server.cpp)
target_link_libraries(test_exchange_server GTest::gtest GTest::gtest_main Boost::filesystem pthread)

# Order generator unit tests
add_executable(test_order_generator test_order_generator.cpp)
target_link_libraries(test_order_generator GTest::gtest GTest::gtest_main Boost::filesystem pthread)

# Integration tests (with TCP networking)
add_executable(test_integration test_integration.cpp)
target_link_libraries(test_integration GTest::gtest GTest::gtest_main Boost::filesystem pthread)
