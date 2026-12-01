# The TLS tests need the test CA, which is created by
# tests/integration/tls/make-test-certs.sh and copied into certs/ (never
# committed). Without it, only the plaintext tests run.
set(tls_certs "")
set(tls_define "")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/certs/ca.pem" AND
   EXISTS "${CMAKE_CURRENT_LIST_DIR}/certs/other-ca.pem")
    set(tls_certs "certs/ca.pem" "certs/other-ca.pem")
    set(tls_define "TDSLITE_SIM_TLS=1")
    message(STATUS "tdslite simulation: TLS tests enabled")
else()
    message(STATUS "tdslite simulation: TLS tests disabled (no certs/ca.pem, certs/other-ca.pem)")
endif()

idf_component_register(SRCS "main.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES nvs_flash esp_netif esp_event
                       EMBED_TXTFILES ${tls_certs})

if(tls_define)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ${tls_define})
endif()
