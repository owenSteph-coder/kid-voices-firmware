#include "kv_console.h"
#include "kv_audio.h"
#include "kv_network_console.h"
#include "kv_messaging.h"
#include "esp_console.h"
#include <stdio.h>

static int command(int argc,char **argv)
{
    kv_storage_command_t cmd;
    if (!kv_storage_command_parse(argc,(const char *const *)argv,&cmd)) {
        printf("Usage: messages | storage | select ID | play [ID] | delete ID | confirm delete ID TOKEN | init-storage | confirm init TOKEN | cancel\n");
        return 1;
    }
    esp_err_t rc=kv_audio_storage_command(&cmd);
    if (rc!=ESP_OK) { printf("Busy/unavailable: %s; retry after current operation\n",esp_err_to_name(rc)); return 1; }
    return 0;
}
esp_err_t kv_console_init(void)
{
    esp_console_repl_config_t config=ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    config.prompt="kid>"; config.max_cmdline_length=128; config.max_cmdline_args=5;
    config.max_history_len=8; config.history_save_path=NULL;
    esp_console_repl_t *repl=NULL;
    esp_err_t rc=esp_console_new_repl_stdio(&config,&repl); if (rc!=ESP_OK) return rc;
    rc=esp_console_register_help_command(); if (rc!=ESP_OK) return rc;
    const char *names[]={"messages","storage","select","play","delete","confirm","init-storage","cancel"};
    for (size_t i=0;i<sizeof(names)/sizeof(names[0]);++i) {
        const esp_console_cmd_t entry={.command=names[i],.help="Kid Voices storage command; messages/storage for status",.func=command};
        rc=esp_console_cmd_register(&entry); if (rc!=ESP_OK) return rc;
    }
    rc=kv_network_console_register(); if (rc!=ESP_OK) return rc;
    rc=kv_messaging_console_register(); if (rc!=ESP_OK) return rc;
    return esp_console_start_repl(repl);
}
