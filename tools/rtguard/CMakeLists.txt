# rtguard: preloaded library that counts allocations, locks and system calls inside the host's audio callback
add_library(rtguard SHARED rtguard.cpp)
target_compile_features(rtguard PRIVATE cxx_std_17)
target_link_libraries(rtguard PRIVATE ${CMAKE_DL_LIBS})
if(NOT APPLE)
    target_link_libraries(rtguard PRIVATE pthread)
endif()
