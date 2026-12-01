# ca.pem: the PEM text of the CA that signed the server's certificate,
# embedded into the firmware (the symbol _binary_ca_pem_start in main.cpp)
idf_component_register(SRCS "main.cpp"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES nvs_flash esp_netif esp_event
                       EMBED_TXTFILES "ca.pem")
