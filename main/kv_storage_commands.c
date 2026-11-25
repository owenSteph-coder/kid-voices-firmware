#include "kv_storage_commands.h"
#include <string.h>

static bool id_ok(const char *id) { uint8_t d[6]; uint64_t seq; return kv_message_id_parse(id,d,&seq); }
static bool token_read(const char *s,uint32_t *out)
{
    if (strlen(s)!=8) return false;
    *out=0;
    for (unsigned i=0;i<8;++i) {
        unsigned d=s[i]>='0'&&s[i]<='9'?(unsigned)(s[i]-'0'):(s[i]>='a'&&s[i]<='f'?(unsigned)(s[i]-'a'+10):16);
        if (d>15) return false;
        *out=(*out<<4)|d;
    }
    return true;
}
bool kv_storage_command_parse(int argc,const char *const *argv,kv_storage_command_t *c)
{
    if (!c || !argv || argc<1 || argc>4) return false;
    memset(c,0,sizeof(*c));
    if (argc==1 && !strcmp(argv[0],"messages")) c->kind=KV_CMD_LIST;
    else if (argc==1 && !strcmp(argv[0],"storage")) c->kind=KV_CMD_INFO;
    else if (argc==1 && !strcmp(argv[0],"init-storage")) c->kind=KV_CMD_INIT;
    else if (argc==1 && !strcmp(argv[0],"cancel")) c->kind=KV_CMD_CANCEL;
    else if ((argc==1 || argc==2) && !strcmp(argv[0],"play")) c->kind=KV_CMD_PLAY;
    else if (argc==2 && !strcmp(argv[0],"select")) c->kind=KV_CMD_SELECT;
    else if (argc==2 && !strcmp(argv[0],"delete")) c->kind=KV_CMD_DELETE;
    else if (argc==4 && !strcmp(argv[0],"confirm") && !strcmp(argv[1],"delete") && token_read(argv[3],&c->token)) {
        c->kind=KV_CMD_CONFIRM_DELETE;
        if (!id_ok(argv[2])) return false;
        strcpy(c->id,argv[2]); return true;
    } else if (argc==3 && !strcmp(argv[0],"confirm") && !strcmp(argv[1],"init") && token_read(argv[2],&c->token)) {
        c->kind=KV_CMD_CONFIRM_INIT; return true;
    } else return false;
    if (argc==2) { if (!id_ok(argv[1])) return false; strcpy(c->id,argv[1]); }
    return true;
}
void kv_storage_confirmation_set(kv_storage_confirmation_t *c,kv_storage_command_kind_t kind,const char *id,uint32_t token,uint64_t now)
{
    memset(c,0,sizeof(*c)); c->pending=true; c->kind=kind; c->token=token; c->expires=now+30000000u;
    if (id) strcpy(c->id,id);
}
bool kv_storage_confirmation_take(kv_storage_confirmation_t *c,const kv_storage_command_t *cmd,uint64_t now)
{
    bool ok=c->pending && now<c->expires && c->token==cmd->token && c->kind==cmd->kind && !strcmp(c->id,cmd->id);
    if (ok || now>=c->expires) c->pending=false;
    return ok;
}
