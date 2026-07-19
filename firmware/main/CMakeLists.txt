# Fail early with an actionable message if Wi-Fi/bridge secrets are missing,
# instead of a cryptic "secrets.h: No such file" deep in the compile.
# secrets.h is gitignored — copy the example and fill in your own values.
if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/secrets.h")
    message(FATAL_ERROR
        "main/secrets.h is missing.\n"
        "  Create it from the template and add your Wi-Fi + bridge URL:\n"
        "      cp main/secrets.h.example main/secrets.h\n"
        "  Then edit main/secrets.h (WIFI_SSID / WIFI_PASS / BRIDGE_URL).\n"
        "  secrets.h is gitignored and must never be committed.")
endif()

idf_component_register(SRCS "main.c" "audio.c" "net.c" "dht11.c" "display.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_http_client esp_wifi esp_netif nvs_flash driver esp_timer esp_lcd)

# Optional PDM clock/data swap without editing source (see board.h):
#   idf.py build -DPDM_SWAP_CLK_DATA=1
# Forward the CMake cache variable to a compiler define so board.h picks it up.
if(DEFINED PDM_SWAP_CLK_DATA)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PDM_SWAP_CLK_DATA=${PDM_SWAP_CLK_DATA})
endif()
