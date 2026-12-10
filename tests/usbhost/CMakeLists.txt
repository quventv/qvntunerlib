if(TARGET qvn_usbhost)
    qvn_add_tests(qvn_usbhost_tests SOURCES usbhost_probe_tests.cpp usbhost_session_tests.cpp LIBS qvn::usbhost)
endif()
