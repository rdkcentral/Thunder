option(LOADER_TEST "Utility to load a plugin in isolation." OFF)
option(HTTPSCLIENT_TEST "Example how to do https requests with Thunder." OFF)
option(WORKERPOOL_TEST "WorkerPool stress test" OFF)
option(JOBLIFETIME_REPRO_TEST "Job lifetime / revoke-race repro tests" OFF)
option(FILE_UNLINK_TEST "File unlink test" OFF)
option(REDIRECT_TEST "Test stream redirection" OFF)
option(MESSAGEBUFFER_TEST "Test message buffer" OFF)
option(DIRECTOUTPUT_TEST "Benchmark direct message output" OFF)
option(UNRAVELLER "reveal thread details" OFF)
option(STREAMJSON_GARBAGE_TEST "Reproducer for issue #1963: infinite loop on garbage data in StreamJSONType::ReceiveData()" OFF)
option(ENABLE_TEST_RUNTIME "Build Thunder test support library for plugin integration tests" OFF)

if(BUILD_TESTS)
    add_subdirectory(unit)

    if(TARGET Thunder)
        find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
        add_test(NAME Thunder_webserver
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/webserver/test_webserver.py $<TARGET_FILE:Thunder>)
        set_tests_properties(Thunder_webserver PROPERTIES TIMEOUT 60)
        install(PROGRAMS webserver/test_webserver.py
            DESTINATION ${CMAKE_INSTALL_BINDIR}
            RENAME Thunder_test_webserver
            COMPONENT ${NAMESPACE}_Test)
    endif()
endif()

if (FILE_UNLINK_TEST)
    add_subdirectory(file-unlink)
endif()

if(HTTPSCLIENT_TEST) 
    add_subdirectory(httpsclient)
endif()

if(LOADER_TEST) 
    add_subdirectory(loader)
endif()

if(REDIRECT_TEST) 
    add_subdirectory(redirect)
endif()

if(WORKERPOOL_TEST)
    add_subdirectory(workerpool-test)
endif()

if(JOBLIFETIME_REPRO_TEST)
    add_subdirectory(job-lifetime-repro)
endif()

if(MESSAGEBUFFER_TEST AND MESSAGING)
    add_subdirectory(message-buffer)
endif()

if(DIRECTOUTPUT_TEST AND MESSAGING)
    add_subdirectory(direct-output)
endif()

if(CYCLICBUFFER_TEST)
    add_subdirectory(cyclic-buffer)
endif()

if(UNRAVELLER)
    add_subdirectory(unraveller)
endif()

if(STREAMJSON_GARBAGE_TEST)
    add_subdirectory(streamjson-garbage)
endif()

if(ENABLE_TEST_RUNTIME AND MESSAGING)
    if(WIN32)
        message(FATAL_ERROR "ENABLE_TEST_RUNTIME is supported on POSIX platforms only")
    endif()
    add_subdirectory(test_support)
endif()
