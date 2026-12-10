if(TARGET qvn::bda)
    qvn_add_tests(qvn_bda_tests SOURCES bda_driver_tests.cpp bda_topology_tests.cpp vendor_extensions_tests.cpp LIBS qvn::bda)
endif()
