#include "kv_network_console.h"
#include "kv_network.h"
#include "esp_console.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Called from a command after linenoise has returned. Direct reads do not echo
 * or enter linenoise history. UART input remains accessible to one REPL owner.
 */
bool kv_network_console_hidden(const char *prompt,char *out,size_t capacity)
{
    size_t n=0; bool overflow=false; int64_t deadline=esp_timer_get_time()+90000000;
    int flags=fcntl(STDIN_FILENO,F_GETFL);
    if (flags<0 || fcntl(STDIN_FILENO,F_SETFL,flags|O_NONBLOCK)<0) return false;
    bool accepted=false;
    static bool skip_lf;
    printf("%s (hidden; Enter accepts, Ctrl+C cancels): ",prompt); fflush(stdout);
    while (esp_timer_get_time()<deadline) {
        char c; int count=read(STDIN_FILENO,&c,1);
        if (count<0 && errno!=EAGAIN && errno!=EWOULDBLOCK && errno!=EINTR) break;
        if (count!=1) { vTaskDelay(pdMS_TO_TICKS(10)); continue; }
        if (skip_lf) { skip_lf=false; if (c=='\n') continue; }
        if (c==3 || c==27) break;
        if (c=='\r'||c=='\n') { skip_lf=c=='\r'; out[n]=0; accepted=!overflow; break; }
        if (c==8 || c==127) { if (n) --n; continue; }
        if ((unsigned char)c<32) { overflow=true; continue; }
        if (n+1<capacity && !overflow) out[n++]=c; else overflow=true;
    }
    bool restored=fcntl(STDIN_FILENO,F_SETFL,flags)==0;
    printf("\n");
    if (!accepted || !restored) { kv_secret_clear(out,capacity); printf("Cancelled, too long, timeout or input error\n"); return false; }
    return true;
}
static bool number(const char *s,uint32_t *value,unsigned base)
{
    if (!s || !s[0] || (base==16 && strlen(s)!=8)) return false;
    for (const char *p=s;*p;++p) if (!((*p>='0'&&*p<='9') || (base==16 && *p>='a'&&*p<='f'))) return false;
    char *end; unsigned long v=strtoul(s,&end,(int)base);
    if (*end || v>UINT32_MAX) return false;
    *value=(uint32_t)v; return true;
}
static int wifi(int argc,char **argv)
{
    kv_network_command_t c={0}; bool valid=argc>=2;
    if (valid && argc==2 && !strcmp(argv[1],"status")) c.kind=KV_NET_WIFI_STATUS;
    else if (valid && argc==2 && !strcmp(argv[1],"connect")) c.kind=KV_NET_CONNECT;
    else if (valid && argc==2 && !strcmp(argv[1],"disconnect")) c.kind=KV_NET_DISCONNECT;
    else if (valid && argc==2 && !strcmp(argv[1],"forget")) c.kind=KV_NET_FORGET_PREVIEW;
    else if (valid && argc==4 && !strcmp(argv[1],"forget") && !strcmp(argv[2],"confirm") && number(argv[3],&c.value,16)) c.kind=KV_NET_FORGET_CONFIRM;
    else if (valid && argc==2 && !strcmp(argv[1],"config")) {
        c.kind=KV_NET_WIFI_CONFIG;
        valid=kv_network_console_hidden("SSID (1..32 bytes)",c.ssid,sizeof(c.ssid)) &&
            kv_network_console_hidden("WPA2/WPA3 passphrase (8..63 ASCII, or64 hex PSK)",c.password,sizeof(c.password)) &&
            kv_wifi_credentials_valid(c.ssid,c.password);
    } else valid=false;
    esp_err_t rc=valid?kv_network_submit(&c):ESP_ERR_INVALID_ARG;
    kv_secret_clear(&c,sizeof(c));
    if (rc!=ESP_OK) printf("Usage: wifi status|config|connect|disconnect|forget|forget confirm TOKEN. Config takes NO inline credentials; retry if busy.\n");
    return rc==ESP_OK?0:1;
}
static int server(int argc,char **argv)
{
    kv_network_command_t c={0}; bool valid=argc>=2;
    if (valid && argc==2 && !strcmp(argv[1],"status")) c.kind=KV_NET_SERVER_STATUS;
    else if (valid && argc==2 && !strcmp(argv[1],"ping")) c.kind=KV_NET_PING;
    else if (valid && argc==3 && !strcmp(argv[1],"interval") && number(argv[2],&c.value,10) && c.value>=10 && c.value<=3600) c.kind=KV_NET_INTERVAL;
    else if (valid && argc==2 && !strcmp(argv[1],"config")) {
        c.kind=KV_NET_SERVER_CONFIG;
        valid=kv_network_console_hidden("Server URL http://PRIVATE_IPV4:PORT",c.url,sizeof(c.url)) && kv_server_url_valid(c.url) &&
            kv_network_console_hidden("Device token (64 lowercase hex)",c.token,sizeof(c.token)) && kv_token_valid(c.token);
    } else valid=false;
    esp_err_t rc=valid?kv_network_submit(&c):ESP_ERR_INVALID_ARG;
    kv_secret_clear(&c,sizeof(c));
    if (rc!=ESP_OK) printf("Usage: server config|status|ping|interval SECONDS(10..3600). Config is interactive, LAN HTTP only; retry if busy.\n");
    return rc==ESP_OK?0:1;
}
esp_err_t kv_network_console_register(void)
{
    const esp_console_cmd_t commands[]={
        {.command="wifi",.help="Wi-Fi status/config/connect/disconnect/forget; config secrets entered hidden",.func=wifi},
        {.command="server",.help="LAN server config/status/ping/interval; token entered hidden",.func=server}};
    for (size_t i=0;i<sizeof(commands)/sizeof(commands[0]);++i) {
        esp_err_t rc=esp_console_cmd_register(&commands[i]); if (rc!=ESP_OK) return rc;
    }
    return ESP_OK;
}
