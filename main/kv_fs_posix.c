#include "kv_fs.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#define KV_BINARY O_BINARY
#else
#define KV_BINARY 0
#endif

static bool path(kv_fs_posix_t *c,const char *name,char out[260])
{
    if (!name || !name[0] || strlen(name)>64 || !strcmp(name,".") || !strcmp(name,"..")) return false;
    for (const char *p=name;*p;++p) if (!((*p>='a'&&*p<='z') || (*p>='0'&&*p<='9') || *p=='.' || *p=='-' || *p=='_')) return false;
    int n=snprintf(out,260,"%s/%s",c->root,name);
    return n>0 && n<260;
}
static int fs_open(void *ctx,const char *name,bool write)
{
    char p[260]; if (!path(ctx,name,p)) return -1;
    return open(p,(write?(O_WRONLY|O_CREAT|O_EXCL):O_RDONLY)|KV_BINARY,0600);
}
static int fs_read(void *ctx,int f,void *p,size_t n)
{
    (void)ctx; if (n>INT_MAX) return -1;
    int rc; do { rc=(int)read(f,p,n); } while (rc<0 && errno==EINTR);
    return rc;
}
static int fs_write(void *ctx,int f,const void *p,size_t n)
{
    (void)ctx; if (n>INT_MAX) return -1;
    int rc; do { rc=(int)write(f,p,n); } while (rc<0 && errno==EINTR);
    return rc;
}
static int fs_seek(void *ctx,int f,size_t at) { (void)ctx; return lseek(f,(off_t)at,SEEK_SET)==(off_t)at?0:-1; }
static int fs_sync(void *ctx,int f)
{
    (void)ctx;
#ifdef _WIN32
    return _commit(f);
#else
    return fsync(f);
#endif
}
static int fs_close(void *ctx,int f) { (void)ctx; return close(f); }
static int fs_replace(void *ctx,const char *a,const char *b)
{
    char from[260],to[260]; if (!path(ctx,a,from) || !path(ctx,b,to)) return -1;
#ifdef _WIN32
    return MoveFileExA(from,to,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)?0:-1;
#else
    return rename(from,to);
#endif
}
static int fs_remove(void *ctx,const char *name) { char p[260]; return path(ctx,name,p)?unlink(p):-1; }
static int fs_stat(void *ctx,const char *name,size_t *size)
{
    char p[260]; if (!path(ctx,name,p)) return -1;
    struct stat st;
    if (stat(p,&st)!=0) return errno==ENOENT?1:-1;
    if (!S_ISREG(st.st_mode) || st.st_size<0) return -1;
    *size=(size_t)st.st_size; return 0;
}
static int fs_list(void *ctx,kv_fs_visit_t visit,void *arg)
{
    kv_fs_posix_t *c=ctx; DIR *dir=opendir(c->root); if (!dir) return -1;
    int rc=0;
    while (true) {
        errno=0; struct dirent *entry=readdir(dir);
        if (!entry) { if (errno) rc=-1; break; }
        if (!strcmp(entry->d_name,".") || !strcmp(entry->d_name,"..")) continue;
        size_t size=0;
        /* Unknown names/directories are still reported, never erased. */
        (void)fs_stat(ctx,entry->d_name,&size);
        if (!visit(arg,entry->d_name,size)) break;
    }
    if (closedir(dir)!=0) rc=-1;
    return rc;
}
static int fs_space(void *ctx,size_t *total,size_t *used)
{
    kv_fs_posix_t *c=ctx; return c->space(c->space_ctx,total,used);
}
bool kv_fs_posix(kv_fs_t *fs,kv_fs_posix_t *c,const char *root,
    int (*space)(void *,size_t *,size_t *),void *space_ctx)
{
    if (!fs || !c || !root || strlen(root)>=sizeof(c->root) || !space) return false;
    memset(c,0,sizeof(*c)); strcpy(c->root,root); c->space=space; c->space_ctx=space_ctx;
    *fs=(kv_fs_t){.ctx=c,.open=fs_open,.read=fs_read,.write=fs_write,.seek=fs_seek,.sync=fs_sync,
        .close=fs_close,.replace=fs_replace,.remove=fs_remove,.stat=fs_stat,.list=fs_list,.space=fs_space};
    return true;
}
