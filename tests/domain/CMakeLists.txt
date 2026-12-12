qvn_add_tests(qvn_domain_tests
    SOURCES contract_tests.cpp event_details_tests.cpp event_vocabulary_tests.cpp frequency_tests.cpp lcn_tests.cpp letter_code_tests.cpp multiplex_tests.cpp packet_id_tests.cpp plp_tests.cpp service_component_tests.cpp service_types_tests.cpp service_vocabulary_tests.cpp transport_packet_tests.cpp
    LIBS qvn::domain)