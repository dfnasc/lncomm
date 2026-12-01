add_library(lncomm_common STATIC
    include/lncomm/adpcm.h
    include/lncomm/crypto.h
    include/lncomm/protocol.h
    src/adpcm.cpp
    src/crypto.cpp
    src/protocol.cpp
)

target_include_directories(lncomm_common PUBLIC include)
target_compile_features(lncomm_common PUBLIC cxx_std_20)
set_target_properties(lncomm_common PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
    target_compile_options(lncomm_common PRIVATE /W4 /utf-8)
else()
    target_compile_options(lncomm_common PRIVATE -Wall -Wextra)
endif()

if(WIN32)
    target_link_libraries(lncomm_common PRIVATE bcrypt)
endif()

if(BUILD_TESTING)
    add_executable(lncomm_common_tests tests/test_common.cpp)
    target_link_libraries(lncomm_common_tests PRIVATE lncomm_common)
    add_test(NAME lncomm_common_tests COMMAND lncomm_common_tests)
endif()
