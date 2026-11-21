/* PNG/JPEG file to Spectrum bitmap and attributes. Network IO belongs to XFS. */
#include "engine.h"
#include "binary_io.h"
#include <math.h>

/* Decoder allocations are bounded even on hosts with more RAM than the cartridge. */
static void* image_alloc(size_t n) { return n <= BINARY_LIMIT ? engine_binary_alloc(n) : NULL; }
static void* image_realloc(void* p, size_t n) { return n <= BINARY_LIMIT ? engine_binary_realloc(p, n) : NULL; }

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 4096
#define STBI_MALLOC image_alloc
#define STBI_REALLOC image_realloc
#define STBI_FREE engine_binary_free
#define STB_IMAGE_IMPLEMENTATION
#include "vendor/stb_image.h"

static const uint8_t* image_pixel(const uint8_t* rgb, int x, int y, int w, int h, int tx, int ty)
{
    static const uint8_t black[3] = { 0, 0, 0 };
    if (tx >= w || ty >= h)
        return black;
    return rgb + 3 * ((ty * y / h) * x + tx * x / w);
}
/* Options are opt-in. Applications own presets; the engine has neutral defaults. */
static int image_number(const char* text, float minimum, float maximum, float* value)
{
    char* end;
    float n=strtof(text,&end);
    if(!*text || end==text || *end || !isfinite(n) || n<minimum || n>maximum)return -3;
    *value=n;return 0;
}
/* image W H [scr] [resize=bilinear] [contrast=0..4] [gamma=0.1..4] [dither=0..1] */
int engine_image_call(const char* input, const char* output, int argc, char* argv[])
{
    if(argc<3)return -3;
    char* tail;
    long w=strtol(argv[1],&tail,10);
    if(!*argv[1] || *tail)return -3;
    long h=strtol(argv[2],&tail,10);
    if(!*argv[2] || *tail || w<1 || w>256 || h<1 || h>192)return -3;
    int scr=0,resize=0;
    float contrast=1.0f,gamma=1.0f,dither=0.0f;
    unsigned seen=0;
    for(int option=3;option<argc;option++) {
        const char* arg=argv[option];unsigned flag;
        if(!strcmp(arg,"scr")){flag=1;scr=1;}
        else if(!strcmp(arg,"resize=bilinear")){flag=2;resize=1;}
        else if(!strncmp(arg,"contrast=",9)){flag=4;if(image_number(arg+9,0,4,&contrast))return -3;}
        else if(!strncmp(arg,"gamma=",6)){flag=8;if(image_number(arg+6,.1f,4,&gamma))return -3;}
        else if(!strncmp(arg,"dither=",7)){flag=16;if(image_number(arg+7,0,1,&dither))return -3;}
        else return -3;
        if(seen&flag)return -3;
        seen|=flag;
    }
    if(scr && (w!=256 || h!=192))return -3;
    struct binary_buffer b = { .limit = BINARY_LIMIT };
    int rc = -2, x, y, n;
    if ((rc = read_file(input, &b)))
        goto done;
    rc = -2;
    if (!b.size || !stbi_info_from_memory(b.data, (int)b.size, &x, &y, &n) || x <= 0 || y <= 0
        || (size_t)x * y > 1024u * 1024u)
        goto done;
    if(!resize && (x!=w || y!=h)){rc=-3;goto done;}
    /* The decoder context is another 2 KiB; keep it off MCU task stacks too. */
    stbi__context *context=engine_binary_alloc(sizeof *context);
    if(!context)goto done;
    stbi__start_mem(context,b.data,(int)b.size);
    uint8_t* rgb=stbi__load_and_postprocess_8bit(context,&x,&y,&n,3);
    engine_binary_free(context);
    if (!rgb)
        goto done;
    /* Aspect-preserving centred bilinear fit, only when explicitly requested. */
    uint8_t* scaled=engine_binary_alloc(w*h*3);
    if(!scaled){stbi_image_free(rgb);goto done;}
    memset(scaled,0,w*h*3);
    float scale=(float)w/x; if((float)h/y<scale)scale=(float)h/y;
    int dw=(int)(x*scale+.5f),dh=(int)(y*scale+.5f);if(dw<1)dw=1;if(dh<1)dh=1;
    int ox=(w-dw)/2,oy=(h-dh)/2;
    for(int yy=0;yy<dh;yy++)for(int xx=0;xx<dw;xx++) {
        float fx=(xx+.5f)*x/dw-.5f,fy=(yy+.5f)*y/dh-.5f;
        if(fx<0)fx=0;if(fy<0)fy=0;
        int x0=(int)fx,y0=(int)fy,x1=x0+1<x?x0+1:x0,y1=y0+1<y?y0+1:y0;
        float tx=fx-x0,ty=fy-y0;
        for(int c=0;c<3;c++) {
            float v=(rgb[(y0*x+x0)*3+c]*(1-tx)+rgb[(y0*x+x1)*3+c]*tx)*(1-ty)
                +(rgb[(y1*x+x0)*3+c]*(1-tx)+rgb[(y1*x+x1)*3+c]*tx)*ty;
            v=(v-128)*contrast+128;if(v<0)v=0;if(v>255)v=255;
            scaled[((yy+oy)*w+xx+ox)*3+c]=(uint8_t)(255*powf(v/255,gamma)+.5f);
        }
    }
    stbi_image_free(rgb);rgb=scaled;x=w;y=h;
    int stride = (w + 7) / 8, rows = (h + 7) / 8;
    size_t pixels = stride * rows * 8, bytes = pixels + stride * rows;
    uint8_t* screen = engine_binary_alloc(bytes);
    if (!screen)
    {
        stbi_image_free(rgb);
        goto done;
    }
    memset(screen, 0, bytes);
    for (int cy = 0; cy < rows; cy++)
        for (int cx = 0; cx < stride; cx++)
        {
            unsigned best = UINT_MAX;
            int paper = 0, ink = 7, bright = 0;
            /* Fit the full Spectrum palette, sharing BRIGHT within each cell. */
            for (int br = 0; br < 2; br++)
                for (int a = 0; a < 8; a++)
                    for (int z = a; z < 8; z++)
                    {
                        unsigned err = 0;
                        int level = br ? 255 : 192;
                        for (int yy = 0; yy < 8; yy++)
                            for (int xx = 0; xx < 8; xx++)
                            {
                                const uint8_t* p = image_pixel(rgb, x, y, w, h, cx * 8 + xx, cy * 8 + yy);
                                unsigned ea = 0, ez = 0;
                                const int bits[3] = { 2, 4, 1 };
                                for (int c = 0; c < 3; c++)
                                {
                                    int da = p[c] - ((a & bits[c]) ? level : 0),
                                        dz = p[c] - ((z & bits[c]) ? level : 0);
                                    const int weight[3]={30,59,11};
                                    ea += da * da * weight[c];
                                    ez += dz * dz * weight[c];
                                }
                                err += ea < ez ? ea : ez;
                            }
                        if (err < best)
                        {
                            best = err;
                            paper = a;
                            ink = z;
                            bright = br;
                        }
                    }
            screen[pixels + cy * stride + cx] = (uint8_t)(bright * 64 + paper * 8 + ink);
            for (int yy = 0; yy < 8; yy++)
            {
                uint8_t bitsout = 0;
                for (int xx = 0; xx < 8; xx++)
                {
                    const uint8_t* p = image_pixel(rgb, x, y, w, h, cx * 8 + xx, cy * 8 + yy);
                    int level = bright ? 255 : 192;
                    unsigned ep = 0, ei = 0;
                    const int bits[3] = { 2, 4, 1 };
                    for (int c = 0; c < 3; c++)
                    {
                        int dp = p[c] - ((paper & bits[c]) ? level : 0),
                            di = p[c] - ((ink & bits[c]) ? level : 0);
                        const int weight[3]={30,59,11};
                        ep += dp * dp * weight[c];
                        ei += di * di * weight[c];
                    }
                    if (ei < ep)
                        bitsout |= 128 >> xx;
                }
                int row = cy * 8 + yy;
                size_t at = scr ? ((row & 192) << 5) | ((row & 7) << 8) | ((row & 56) << 2) | cx
                                : row * stride + cx;
                screen[at] = bitsout;
            }
        }
    /* Opt-in serpentine Floyd-Steinberg diffusion with a fixed 8x8 palette. */
    float* errors=dither>0?engine_binary_alloc((w+2)*6*sizeof(float)):NULL;
    if(dither>0 && !errors){engine_binary_free(screen);stbi_image_free(rgb);goto done;}
    if(errors) {
        memset(errors,0,(w+2)*6*sizeof(float));memset(screen,0,pixels);
        for(int yy=0;yy<h;yy++) {
            int dir=yy&1?-1:1;float* cur=errors+(yy&1)*(w+2)*3;float* nextrow=errors+(!(yy&1))*(w+2)*3;
            memset(nextrow,0,(w+2)*3*sizeof(float));
            for(int xx=dir>0?0:w-1;xx>=0&&xx<w;xx+=dir) {
                uint8_t a=screen[pixels+(yy/8)*stride+xx/8];int level=a&64?255:192;
                float v[3],ep=0,ei=0;const int mask[3]={2,4,1},weight[3]={30,59,11};
                for(int c=0;c<3;c++) {
                    v[c]=rgb[(yy*w+xx)*3+c]+cur[(xx+1)*3+c];if(v[c]<0)v[c]=0;if(v[c]>255)v[c]=255;
                    float dp=v[c]-(((a>>3)&mask[c])?level:0),di=v[c]-((a&mask[c])?level:0);
                    ep+=dp*dp*weight[c];ei+=di*di*weight[c];
                }
                int bit=ei<ep,colour=bit?(a&7):((a>>3)&7);
                size_t at=scr?((yy&192)<<5)|((yy&7)<<8)|((yy&56)<<2)|(xx/8):yy*stride+xx/8;
                if(bit)screen[at]|=128>>(xx%8);
                for(int channel=0;channel<3;channel++) {
                    float e=(v[channel]-((colour&mask[channel])?level:0))*dither;
                    cur[(xx+1+dir)*3+channel]+=e*7/16;
                    nextrow[(xx+1-dir)*3+channel]+=e*3/16;nextrow[(xx+1)*3+channel]+=e*5/16;nextrow[(xx+1+dir)*3+channel]+=e/16;
                }
            }
        }
        engine_binary_free(errors);
    }
    rc = write_file(output, screen, bytes);
    engine_binary_free(screen);
    stbi_image_free(rgb);
done:
    engine_binary_free(b.data);
    return rc;
}


#ifdef PICO_ON_DEVICE

int engine_binary_inflate(void *dst,size_t size,const void *src,size_t packed)
{
    stbi__zbuf *z=engine_binary_alloc(sizeof *z);
    if(!z)return 0;
    memset(z,0,sizeof *z);z->zbuffer=(stbi_uc *)src;z->zbuffer_end=z->zbuffer+packed;
    int ok=stbi__do_zlib(z,dst,(int)size,0,0) && (size_t)(z->zout-z->zout_start)==size;
    engine_binary_free(z);return ok;
}
#endif
