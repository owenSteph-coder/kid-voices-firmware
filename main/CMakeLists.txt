idf_component_register(SRCS "hello_world_main.c" "kv_buttons.c" "kv_audio.c" "kv_audio_pcm.c"
                            "kv_voice_state.c" "kv_record_buffer.c" "kv_voice_process.c"
                            "kv_wav.c" "kv_fs_posix.c" "kv_storage.c" "kv_message_manager.c"
                            "kv_storage_commands.c" "kv_message_service.c" "kv_console.c"
                            "kv_net_policy.c" "kv_net_protocol.c" "kv_device_config.c" "kv_wifi.c"
                            "kv_http_client.c" "kv_network.c" "kv_network_console.c"
                            "kv_messaging.c" "kv_msg_journal.c" "kv_msg_protocol.c"
                       PRIV_REQUIRES freertos log esp32_s31_korvo_1 button esp_codec_dev esp_driver_i2s esp_timer heap
                                     joltwallet__littlefs console esp_partition spi_flash esp_hw_support
                                     esp_wifi esp_event esp_netif nvs_flash esp_http_client espressif__cjson mbedtls
                       INCLUDE_DIRS ""
                       EMBED_FILES "assets/voice_sample.wav"
                       EMBED_TXTFILES "assets/kid_voices_test_ca.pem")
