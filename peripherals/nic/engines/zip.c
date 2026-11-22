/* Sequential ZIP reader. Small archives stay in heap; large archives retain
 * only their final 65557 bytes (EOCD + maximum comment). No HTTP ranges, seeks,
 * archive cache files, or caller-supplied offsets are needed. */
#include "engine.h"
#include "binary_io.h"
#include <stdio.h>
#define MINIZ_NO_MALLOC
#define MINIZ_NO_STDIO
#define MINIZ_NO_TIME
#include "vendor/miniz/miniz_tinfl.c"

#define ZIP_HEAP_LIMIT (1024u * 1024u)
#define ZIP_TAIL_SIZE 65557u
#define ZIP_IO_SIZE 4096u

struct zip_reader {
    const char *spec;
    struct xfs_engine_mount_t *mount;
    struct xfs_handle_t handle;
    struct binary_buffer small;
    uint32_t size, position, tail_next, tail_size;
    int large, error;
    uint8_t tail[ZIP_TAIL_SIZE], io[ZIP_IO_SIZE];
    char name[1024];
};
struct zip_member {
    uint32_t offset, packed, size, crc;
    uint16_t flags, method;
};
struct zip_inflater {
    tinfl_decompressor state;
    uint8_t window[TINFL_LZ_DICT_SIZE];
};
static uint16_t u16(const uint8_t *p) { return p[0] | ((uint16_t)p[1] << 8); }
static uint32_t u32(const uint8_t *p) { return u16(p) | ((uint32_t)u16(p+2) << 16); }
static uint32_t crc_update(uint32_t crc, const uint8_t *p, size_t n)
{
    while (n--) {
        crc ^= *p++;
        for (int k=0;k<8;k++) crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u);
    }
    return crc;
}
static void reader_close(struct zip_reader *r)
{
    if (r->mount) engine_fs_close(r->mount,&r->handle);
    r->mount=NULL;
}
static int reader_open(struct zip_reader *r)
{
    int mount; const char *path;
    reader_close(r);
    if (engine_fs_parse_mount_spec(r->spec,&mount,&path)) return r->error=-2;
    int rc=engine_fs_open_read(mount,path,&r->handle,&r->mount);
    r->position=0;
    if (rc) return r->error=rc==ENGINE_FS_RATE_LIMIT?rc:-2;
    return 0;
}
static int32_t reader_read(struct zip_reader *r, void *p, uint32_t n)
{
    int32_t got=r->mount->engine->read(r->mount,&r->handle,p,n);
    if (got<0) r->error=got==-429?ENGINE_FS_RATE_LIMIT:-2;
    if (got>(int32_t)n) {r->error=-2;return -1;}
    if (got>0) r->position+=(uint32_t)got;
    return got;
}
/* First pass determines the size even for chunked HTTP responses. Switch to
 * the bounded tail at exactly 1 MiB, freeing the prefix immediately. */
static int reader_scan(struct zip_reader *r)
{
    r->small.limit=ZIP_HEAP_LIMIT-1;
    if (reader_open(r)) return r->error;
    int mount; const char *path;
    if (engine_fs_parse_mount_spec(r->spec,&mount,&path)) return -2;
    int64_t hint=engine_fs_read_size(r->mount,&r->handle,path);
    if (hint>UINT32_MAX) return -3;
    r->large=hint>=ZIP_HEAP_LIMIT;
    for (;;) {
        int32_t n=reader_read(r,r->io,sizeof r->io);
        if (n<0) return r->error;
        if (!n) break;
        if ((uint32_t)n>UINT32_MAX-r->size) return -3;
        r->size+=(uint32_t)n;
        if (!r->large) {
            if (r->size>=ZIP_HEAP_LIMIT) {
                engine_binary_free(r->small.data);
                memset(&r->small,0,sizeof r->small);
                r->large=1;
            } else if (append(&r->small,r->io,(size_t)n)) return -2;
        }
        size_t first=ZIP_TAIL_SIZE-r->tail_next;
        if (first>(size_t)n) first=(size_t)n;
        memcpy(r->tail+r->tail_next,r->io,first);
        memcpy(r->tail,r->io+first,(size_t)n-first);
        r->tail_next=(r->tail_next+(uint32_t)n)%ZIP_TAIL_SIZE;
        r->tail_size=r->size<ZIP_TAIL_SIZE?r->size:ZIP_TAIL_SIZE;
    }
    reader_close(r);
    return 0;
}
/* Memory covers small archives and the tail of large ones. Other offsets are
 * reached by reopening and discarding bytes. Reads stay sequential on XFS. */
static int reader_at(struct zip_reader *r,uint32_t offset,void *dest,uint32_t n)
{
    if (offset>r->size || n>r->size-offset) return -3;
    if (!r->large) {memcpy(dest,r->small.data+offset,n);return 0;}
    uint32_t tail_start=r->size-r->tail_size;
    if (offset>=tail_start) {
        uint32_t p=(r->tail_next+ZIP_TAIL_SIZE-r->tail_size+offset-tail_start)%ZIP_TAIL_SIZE;
        uint32_t first=ZIP_TAIL_SIZE-p;if(first>n)first=n;
        memcpy(dest,r->tail+p,first);memcpy((uint8_t*)dest+first,r->tail,n-first);
        return 0;
    }
    if (!r->mount || r->position>offset) if(reader_open(r))return r->error;
    while(r->position<offset) {
        uint32_t skip=offset-r->position;if(skip>sizeof r->io)skip=sizeof r->io;
        if(reader_read(r,r->io,skip)<=0)return r->error?r->error:-3;
    }
    while(n) {
        int32_t got=reader_read(r,dest,n);
        if(got<=0)return r->error?r->error:-3;
        dest=(uint8_t*)dest+got;n-=(uint32_t)got;
    }
    return 0;
}
static int output_bytes(struct xfs_engine_mount_t *m,struct xfs_handle_t *h,const void *p,uint32_t n)
{
    return m->engine->write(m,h,p,n)==(int32_t)n?0:-2;
}
static int extract(struct zip_reader *r,const struct zip_member *m,const char *name,
                   struct xfs_engine_mount_t *out,struct xfs_handle_t *h,uint32_t cd_start)
{
    uint8_t header[30];
    uint32_t offset=m->offset;
    size_t nl=strlen(name);
    if ((m->flags & (1u|32u|64u|8192u)) || (m->method!=0 && m->method!=8)
        || offset>cd_start || cd_start-offset<30) return -3;
    if(reader_at(r,offset,header,30))return r->error?r->error:-3;
    uint32_t hs=30u+u16(header+26)+u16(header+28);
    if(u32(header)!=0x04034b50 || u16(header+6)!=m->flags || u16(header+8)!=m->method
       || u16(header+26)!=nl || hs>cd_start-offset || m->packed>cd_start-offset-hs)return -3;
    if(!(m->flags&8) && (u32(header+14)!=m->crc || u32(header+18)!=m->packed || u32(header+22)!=m->size))return -3;
    if(reader_at(r,offset+30,r->name,(uint32_t)nl) || memcmp(name,r->name,nl))return r->error?r->error:-3;
    offset+=hs;
    uint32_t remaining=m->packed, produced=0, crc=~0u;
    if(m->method==0) {
        if(m->packed!=m->size)return -3;
        while(remaining) {
            uint32_t n=remaining<ZIP_IO_SIZE?remaining:ZIP_IO_SIZE;
            int rc=reader_at(r,offset,r->io,n);if(rc)return rc;
            crc=crc_update(crc,r->io,n);
            if(output_bytes(out,h,r->io,n))return -2;
            remaining-=n;offset+=n;produced+=n;
        }
    } else {
        struct zip_inflater *z=engine_binary_alloc(sizeof *z);
        if(!z)return -2;
        tinfl_init(&z->state);
        uint32_t in_count=0,in_pos=0,window_pos=0;
        int rc=-3;
        for (;;) {
            if(in_pos==in_count && remaining) {
                in_count=remaining<ZIP_IO_SIZE?remaining:ZIP_IO_SIZE;in_pos=0;
                rc=reader_at(r,offset,r->io,in_count);if(rc)break;
                offset+=in_count;remaining-=in_count;
            }
            size_t in=in_count-in_pos,out_size=TINFL_LZ_DICT_SIZE-window_pos;
            tinfl_status status=tinfl_decompress(&z->state,r->io+in_pos,&in,z->window,
                z->window+window_pos,&out_size,remaining?TINFL_FLAG_HAS_MORE_INPUT:0);
            in_pos+=(uint32_t)in;
            if(out_size>m->size-produced){rc=-3;break;}
            crc=crc_update(crc,z->window+window_pos,out_size);
            if(output_bytes(out,h,z->window+window_pos,(uint32_t)out_size)){rc=-2;break;}
            produced+=(uint32_t)out_size;window_pos=(window_pos+(uint32_t)out_size)&(TINFL_LZ_DICT_SIZE-1);
            if(status==TINFL_STATUS_DONE) {rc=remaining || in_pos!=in_count?-3:0;break;}
            if(status<0 || (!in&&!out_size)) {rc=-3;break;}
        }
        engine_binary_free(z);
        if(rc)return rc;
    }
    if(produced!=m->size || ~crc!=m->crc)return -3;
    return 0;
}

/* Output list remains LE strings [count, name, size, ...]. Extract still takes
 * only the exact member name. ZIP64, spanning and unsupported methods fail.
 * A central directory larger than the tail needs one extra sequential pass. */
int engine_zip_call(const char *input,const char *output,int argc,char *argv[])
{
    if(argc<2 || argc>3 || (!strcmp(argv[1],"extract")?argc!=3:strcmp(argv[1],"list")||argc!=2)
       || !output || !*output || strchr(output,':'))return -3;
    int mount;const char *path;
    if(engine_fs_parse_mount_spec(input,&mount,&path))return -3;
    if(engine_fs_ram_source_aliases_destination(mount,path,output))return -3;
    struct zip_reader *r=engine_binary_alloc(sizeof *r);
    if(!r)return -2;
    memset(r,0,sizeof *r);r->spec=input;
    struct xfs_engine_mount_t out={0};struct xfs_handle_t h={0};
    int opened=0,rc=reader_scan(r),found=0;
    struct zip_member selected={0};
    if(rc)goto done;
    rc=-3;
    if(r->size<22)goto done;
    uint32_t e=r->size-22,low=r->size-r->tail_size;
    uint8_t header[46];
    for(;;) {
        if(reader_at(r,e,header,22))goto done;
        if(u32(header)==0x06054b50 && (uint32_t)u16(header+20)==r->size-e-22)break;
        if(e==low)goto done;
        --e;
    }
    uint16_t count=u16(header+10);
    uint32_t cd=u32(header+16),cdsize=u32(header+12),pos=cd;
    if(u16(header+4)||u16(header+6)||u16(header+8)!=count||count==65535
       || cd>e || cdsize>e-cd)goto done;
    uint32_t end=cd+cdsize;
    if(argc==2) {
        if(engine_fs_ram_mount(&out)||engine_fs_ram_open_write(&out,&h,output)){rc=-2;goto done;}
        opened=1;
        char number[24];snprintf(number,sizeof number,"%u",count);
        if(engine_fs_write_le_string(&out,&h,number)){rc=-2;goto done;}
    }
    uint32_t list_bytes=0;
    for(unsigned i=0;i<count;i++) {
        rc=-3;
        if(pos>end || end-pos<46 || reader_at(r,pos,header,46) || u32(header)!=0x02014b50)goto done;
        uint32_t nl=u16(header+28),extra=u16(header+30),comment=u16(header+32);
        if(!nl || nl>1023 || nl+extra+comment>end-pos-46 || u16(header+34)
           || u32(header+20)==UINT32_MAX || u32(header+24)==UINT32_MAX || u32(header+42)==UINT32_MAX)goto done;
        if(reader_at(r,pos+46,r->name,nl) || memchr(r->name,0,nl))goto done;
        r->name[nl]=0;
        if(argc==2) {
            char number[24];snprintf(number,sizeof number,"%lu",(unsigned long)u32(header+24));
            list_bytes+=nl+strlen(number)+6;
            if(list_bytes>ZIP_HEAP_LIMIT)goto done;
            if(engine_fs_write_le_string(&out,&h,r->name)||engine_fs_write_le_string(&out,&h,number)){rc=-2;goto done;}
        } else if(!strcmp(r->name,argv[2])) {
            if(found++)goto done;
            selected=(struct zip_member){u32(header+42),u32(header+20),u32(header+24),u32(header+16),u16(header+8),u16(header+10)};
        }
        pos+=46+nl+extra+comment;
    }
    if(pos!=end || (argc==3 && !found)){rc=-3;goto done;}
    if(argc==3) {
        /* Close any directory-scan connection before mounting/opening output. */
        reader_close(r);
        if(engine_fs_ram_mount(&out)||engine_fs_ram_open_write(&out,&h,output)){rc=-2;goto done;}
        opened=1;
        rc=extract(r,&selected,argv[2],&out,&h,cd);
    } else rc=0;
done:
    if(r->error)rc=r->error;
    reader_close(r);
    if(opened) {
        if(out.engine->close(&out,&h) && !rc)rc=-2;
        out.engine->free_handle(&out,&h);
        if(rc)out.engine->unlink(&out,output);
    }
    if(out.mount_data)out.engine->unmount(out.engine,&out);
    engine_binary_free(r->small.data);engine_binary_free(r);
    return rc;
}
