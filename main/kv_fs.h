#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool (*kv_fs_visit_t)(void *ctx,const char *name,size_t size);
typedef struct {
    void *ctx;
    int (*open)(void *ctx,const char *name,bool write_exclusive);
    int (*read)(void *ctx,int file,void *data,size_t bytes);
    int (*write)(void *ctx,int file,const void *data,size_t bytes);
    int (*seek)(void *ctx,int file,size_t offset);
    int (*sync)(void *ctx,int file);
    int (*close)(void *ctx,int file);
    int (*replace)(void *ctx,const char *from,const char *to);
    int (*remove)(void *ctx,const char *name);
    /* 0 found, 1 not found, -1 IO error */
    int (*stat)(void *ctx,const char *name,size_t *size);
    int (*list)(void *ctx,kv_fs_visit_t visit,void *arg);
    int (*space)(void *ctx,size_t *total,size_t *used);
} kv_fs_t;
typedef struct {
    char root[192];
    int (*space)(void *ctx,size_t *total,size_t *used);
    void *space_ctx;
} kv_fs_posix_t;
bool kv_fs_posix(kv_fs_t *fs,kv_fs_posix_t *ctx,const char *root,
    int (*space)(void *,size_t *,size_t *),void *space_ctx);
