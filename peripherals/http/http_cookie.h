#ifndef FUSE_HTTP_COOKIE_H
#define FUSE_HTTP_COOKIE_H

/* Mount-owned, bounded session cookies. No disk storage or global browser jar.
 * Downloads retain the jar while their worker can still receive headers. */
#include <ctype.h>
#include <errno.h>
#include "http_cookie_platform.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define HTTP_COOKIE_SLOTS 4
#define HTTP_COOKIE_VALUE 512
struct http_cookie {
    char name[64], value[HTTP_COOKIE_VALUE], domain[128], path[128];
    time_t expires;
    unsigned long age;
    unsigned live:1, secure:1, host_only:1;
};
struct http_cookie_jar {
    http_cookie_mutex_t lock;
    unsigned refs;
    /* Optional mount transport cleanup; idle connections do not retain us. */
    void (*transport_cleanup)(struct http_cookie_jar *);
    unsigned long clock;
    char origin[128];
    /* Mount session authorization is restricted to this TLS host and port. */
    unsigned authorization_port;
    char *authorization;
    struct http_cookie entries[HTTP_COOKIE_SLOTS];
};
static inline void http_cookie_lower(char *s) {
    for (; *s; ++s) *s=(char)tolower((unsigned char)*s);
}
static inline struct http_cookie_jar *http_cookie_new(const char *host) {
    struct http_cookie_jar *jar=http_cookie_alloc(sizeof *jar);
    if (!jar) return NULL;
    if (http_cookie_mutex_init(&jar->lock)) { http_cookie_free(jar);return NULL; }
    jar->refs=1;
    /* Mount hostnames can include a port. IPv6 is always host-only. */
    size_t n=host[0]=='['?strcspn(host,"]")+1:strcspn(host,":");
    if (n>=sizeof jar->origin) n=sizeof jar->origin-1;
    memcpy(jar->origin,host,n);http_cookie_lower(jar->origin);
    return jar;
}
static inline int http_mount_authorize(struct http_cookie_jar *jar, const char *authority,
                                       const char *scheme, const char *credential) {
    size_t n = strlen(scheme), m = strlen(credential);
    if (!n || n > 63 || !m || m > 255) return -1;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = scheme[i];
        if (c > 126 || (!isalnum(c) && !strchr("!#$%&'*+-.^_`|~", c))) return -1;
    }
    for (size_t i = 0; i < m; ++i)
        if ((unsigned char)credential[i] < 32 || (unsigned char)credential[i] > 126) return -1;
    /* Use precisely the authority understood by the HTTP client's host:port parser. */
    const char *port = strchr(authority, ':');
    size_t host_len = port ? (size_t)(port - authority) : strlen(authority);
    if (!host_len || strlen(jar->origin) != host_len || strpbrk(authority, "@/\\?#")) return -1;
    for (size_t i = 0; i < host_len; ++i)
        if ((unsigned char)authority[i] <= 32 || (unsigned char)authority[i] >= 127) return -1;
    unsigned number = 443;
    if (port) {
        number = 0;
        while (*++port) {
            if (*port < '0' || *port > '9') return -1;
            number = number * 10 + (unsigned)(*port - '0');
            if (number > 65535) return -1;
        }
        if (!number) return -1;
    }
    jar->authorization = http_cookie_alloc(n + 1 + m + 1);
    if (!jar->authorization) return -2;
    snprintf(jar->authorization, n + 1 + m + 1, "%s %s", scheme, credential);
    jar->authorization_port = number;
    return 0;
}
static inline void http_cookie_retain(struct http_cookie_jar *jar) {
    if (!jar) return;
    http_cookie_mutex_lock(&jar->lock);++jar->refs;http_cookie_mutex_unlock(&jar->lock);
}
static inline void http_cookie_release(struct http_cookie_jar *jar) {
    if (!jar) return;
    http_cookie_mutex_lock(&jar->lock);unsigned refs=--jar->refs;http_cookie_mutex_unlock(&jar->lock);
    if (!refs) {
        if (jar->authorization) {
            volatile char *p = jar->authorization;
            while (*p) *p++ = 0;
            http_cookie_free(jar->authorization);
        }
        if (jar->transport_cleanup) jar->transport_cleanup(jar);
        http_cookie_mutex_destroy(&jar->lock);
        http_cookie_free(jar);
    }
}
static inline int http_cookie_domain(const char *host,const char *domain) {
    size_t h=strlen(host),d=strlen(domain);
    return h>=d && !strcasecmp(host+h-d,domain) && (h==d || host[h-d-1]=='.');
}
static inline int http_cookie_path(const char *request,const char *path) {
    size_t n=strlen(path);
    return !strncmp(request,path,n) && (path[n-1]=='/' || !request[n] || request[n]=='/' || request[n]=='?');
}
static inline char *http_cookie_trim(char *s) {
    while (*s==' ' || *s=='\t')++s;
    size_t n=strlen(s);while(n && (s[n-1]==' ' || s[n-1]=='\t'))s[--n]=0;
    return s;
}
/* Cookie-date tokens accept the usual RFC1123, RFC850 and asctime forms.
 * UTC civil-date conversion avoids timegm/strptime platform dependencies. */
static inline time_t http_cookie_date(char *s) {
    int day=0,month=0,year=-1,hour=-1,min=0,sec=0;char *save=NULL;
    for(char *t=strtok_r(s," ,-/\t",&save);t;t=strtok_r(NULL," ,-/\t",&save)) {
        int a,b,c;char tail;
        if(hour<0 && sscanf(t,"%d:%d:%d%c",&a,&b,&c,&tail)==3){hour=a;min=b;sec=c;continue;}
        const char *months="JanFebMarAprMayJunJulAugSepOctNovDec";
        if(!month && strlen(t)>=3)for(int i=0;i<12;i++)if(!strncasecmp(t,months+3*i,3)){month=i+1;break;}
        if(sscanf(t,"%d%c",&a,&tail)==1){if(!day && a>=1 && a<=31)day=a;else if(year<0)year=a;}
    }
    if(year>=0 && year<70)year+=2000;else if(year<100 && year>=70)year+=1900;
    if(year<1601 || !month || !day || hour<0 || hour>23 || min>59 || min<0 || sec>59 || sec<0)return 0;
    int y=year-(month<=2),era=y/400,yoe=y-era*400;
    int doy=(153*(month+(month>2?-3:9))+2)/5+day-1;
    int64_t days=(int64_t)era*146097+yoe*365+yoe/4-yoe/100+doy-719468;
    time_t result=(time_t)(days*86400+hour*3600+min*60+sec);
    return result?result:1;
}
static inline void http_cookie_receive_impl(struct http_cookie_jar *jar,const char *host,
                                      const char *path,int tls,const char *line,char *text,struct http_cookie *c) {
    if(!jar || strncasecmp(line,"Set-Cookie:",11))return;
    line+=11;if(strlen(line)>=1024 || strlen(host)>=128)return;
    strcpy(text,line);char *save=NULL;
    char *pair=strtok_r(text,";",&save);if(!pair)return;pair=http_cookie_trim(pair);
    char *eq=strchr(pair,'=');if(!eq)return;*eq++=0;
    char *name=http_cookie_trim(pair),*value=http_cookie_trim(eq);
    if(!*name || strlen(name)>=64 || strlen(value)>=HTTP_COOKIE_VALUE)return;
    for(const char *p=name;*p;p++)if(!isalnum((unsigned char)*p) && !strchr("!#$%&'*+-.^_`|~",*p))return;
    for(const char *q=value;*q;q++)if((unsigned char)*q<32 || (unsigned char)*q>=127 || *q==';')return;
    strcpy(c->name,name);strcpy(c->value,value);strcpy(c->domain,host);http_cookie_lower(c->domain);c->host_only=1;
    /* Default path is the request directory, excluding query parameters. */
    if(!path || *path!='/')path="/";
    size_t n=strcspn(path,"?");while(n && path[n-1]!='/')--n;
    if(n>1)--n;if(!n)n=1;if(n>=sizeof c->path)return;memcpy(c->path,path,n);c->path[n]=0;
    int max_age_set=0,domain_set=0,path_set=0;time_t now=time(NULL);if(now<1)now=1;
    for(char *a=strtok_r(NULL,";",&save);a;a=strtok_r(NULL,";",&save)) {
        a=http_cookie_trim(a);char *v=strchr(a,'=');if(v){*v++=0;v=http_cookie_trim(v);}a=http_cookie_trim(a);
        if(!strcasecmp(a,"Secure"))c->secure=1;
        else if(v && !strcasecmp(a,"Domain")) {
            if(*v=='.')++v;
            if(!*v || strlen(v)>=sizeof c->domain || !http_cookie_domain(host,v))return;
            /* Never broaden beyond the mount's origin without a public-suffix
             * database. A valid broader attribute is safely narrowed to host-only. */
            if(!strcasecmp(v,jar->origin) && !strchr(host,':') && strspn(host,"0123456789.")!=strlen(host)) {strcpy(c->domain,v);http_cookie_lower(c->domain);c->host_only=0;}
            domain_set=1;
        } else if(v && !strcasecmp(a,"Path") && *v=='/') {
            if(strlen(v)>=sizeof c->path)return;strcpy(c->path,v);path_set=1;
        } else if(v && !strcasecmp(a,"Max-Age")) {
            char *end;errno=0;long long age=strtoll(v,&end,10);
            if(end!=v && !*end) {max_age_set=1;c->expires=age<=0?1:now+(time_t)(age>315360000LL?315360000LL:age);}
        } else if(v && !strcasecmp(a,"Expires") && !max_age_set)c->expires=http_cookie_date(v);
    }
    if(c->secure && !tls)return;
    if(!strncmp(c->name,"__Secure-",9) && (!tls || !c->secure))return;
    if(!strncmp(c->name,"__Host-",7) && (!tls || !c->secure || domain_set || !path_set || strcmp(c->path,"/")))return;
    http_cookie_mutex_lock(&jar->lock);
    int slot=-1,empty=-1,oldest=0;
    for(int i=0;i<HTTP_COOKIE_SLOTS;i++) {
        struct http_cookie *e=&jar->entries[i];
        if(e->live && e->expires && e->expires<=now)e->live=0;
        if(!e->live){if(empty<0)empty=i;continue;}
        if(!tls && e->secure && !strcmp(e->name,c->name) && http_cookie_domain(c->domain,e->domain) && http_cookie_path(c->path,e->path)) {http_cookie_mutex_unlock(&jar->lock);return;}
        if(!strcmp(e->name,c->name) && !strcmp(e->domain,c->domain) && !strcmp(e->path,c->path))slot=i;
        if(e->age<jar->entries[oldest].age)oldest=i;
    }
    if(slot<0)slot=empty>=0?empty:oldest;
    if(c->expires && c->expires<=now) {if(jar->entries[slot].live && !strcmp(jar->entries[slot].name,c->name) && !strcmp(jar->entries[slot].domain,c->domain) && !strcmp(jar->entries[slot].path,c->path))jar->entries[slot].live=0;}
    else {c->live=1;c->age=++jar->clock;jar->entries[slot]=*c;}
    http_cookie_mutex_unlock(&jar->lock);
}
static inline void http_cookie_receive(struct http_cookie_jar *jar,const char *host,
                                      const char *path,int tls,const char *line) {
    if(!jar || strncasecmp(line,"Set-Cookie:",11) || strlen(line+11)>=1024)return;
    struct cookie_parse { char text[1024];struct http_cookie value; };
    struct cookie_parse *p=http_cookie_alloc(sizeof *p);
    if(!p)return;
    http_cookie_receive_impl(jar,host,path,tls,line,p->text,&p->value);
    http_cookie_free(p);
}
static inline char *http_cookie_request(struct http_cookie_jar *jar,const char *host,const char *path,int tls) {
    if(!jar)return NULL;if(!path || *path!='/')path="/";
    const size_t capacity=HTTP_COOKIE_SLOTS*(64+HTTP_COOKIE_VALUE+3)+12;
    char *result=http_cookie_alloc(capacity);if(!result)return NULL;
    strcpy(result,"Cookie: ");size_t used=8;time_t now=time(NULL);if(now<1)now=1;int order[HTTP_COOKIE_SLOTS],count=0;
    http_cookie_mutex_lock(&jar->lock);
    for(int i=0;i<HTTP_COOKIE_SLOTS;i++) {
        struct http_cookie *e=&jar->entries[i];
        if(e->live && e->expires && e->expires<=now)e->live=0;
        if(!e->live || (e->secure && !tls) || (e->host_only?strcasecmp(host,e->domain):!http_cookie_domain(host,e->domain)) || !http_cookie_path(path,e->path))continue;
        int j=count++;while(j && strlen(jar->entries[order[j-1]].path)<strlen(e->path)){order[j]=order[j-1];--j;}order[j]=i;
    }
    for(int k=0;k<count;k++) {
        struct http_cookie *e=&jar->entries[order[k]];
        used+=(size_t)snprintf(result+used,capacity-used,"%s%s=%s",k?"; ":"",e->name,e->value);
    }
    http_cookie_mutex_unlock(&jar->lock);
    if(!count){http_cookie_free(result);return NULL;}return result;
}
#endif
