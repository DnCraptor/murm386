/* Host test of the stream layer against a mock FDOS backend.
 * cc -DPICO_RP2350=1 -I<directory-containing-empty-pico.h> \
 *    -Wall -Wextra -Werror stdio_host_test.c -o stdio_host_test
 * Does not exercise the actual DOS filesystem implementation. */
#include <assert.h>
#include <stdlib.h>
#include <unistd.h>
#include "../../src/compat/frank/stdio.c"
static FILE *handles[32];
static int low_allocs, low_frees;
void *arm_native_dos_alloc_low(size_t n) { ++low_allocs; return malloc(n); }
void arm_native_dos_free_low(void *p) { ++low_frees; free(p); }
void *arm_native_app_malloc(size_t n) { return malloc(n); }
void arm_native_app_free(void *p) { free(p); }
/* This filesystem regression deliberately uses redirected streams. */
long frank_text_console_write(int handle,const unsigned char *p,size_t n)
{ (void)handle;(void)p;(void)n;return -1; }
uint32_t arm_elf_yield(void) { return 0; }
bool terminate_requested(void) { return false; }
int frank_fd_open(void *b,const char *path,int mode,int plus)
{
    (void)b;
    char m[4]={(char)mode,'b',plus?'+':0,0};
    FILE *f=fopen(path,m); if(!f)return -2;
    for(int i=3;i<32;i++) if(!handles[i]){handles[i]=f;return i;}
    fclose(f);return -4;
}
int frank_fd_close(int h) { if(!handles[h])return -6; int rc=fclose(handles[h]);handles[h]=NULL;return rc?-5:0; }
int frank_fd_commit(int h) { return fflush(handles[h])?-5:0; }
long frank_fd_read(void *b,int h,void *p,size_t n) { (void)b;assert(n<=FRANK_IO_CHUNK);return (long)fread(p,1,n,handles[h]); }
long frank_fd_write(void *b,int h,const void *p,size_t n) { (void)b;assert(n<=FRANK_IO_CHUNK);return (long)fwrite(p,1,n,handles[h]); }
long frank_fd_seek(int h,long o,int w) { return fseek(handles[h],o,w)?-25:ftell(handles[h]); }
int frank_fd_remove(void *b,const char *p) { (void)b;return remove(p)?-2:0; }
int frank_fd_rename(void *b,const char *a,const char *p) { (void)b;return rename(a,p)?-2:0; }
/* Deterministic directory backend: two independent searches share the
 * same scratch allocation, with their cursor stored only in DTA bytes. */
int frank_fd_resolve(void *b,const char *p,char out[FRANK_PATH_MAX])
{
    (void)b;
    if(!strcmp(p,"./") || !strcmp(p,"./.") || !strcmp(p,"C:\\WORK\\") || !strcmp(p,"C:\\WORK\\SUB\\..")) {
        strcpy(out,"C:\\WORK");return FRANK_ATTR_DIR;
    }
    if(!strcmp(p,"./SUB") || !strcmp(p,"C:\\WORK\\SUB\\")) {
        strcpy(out,"C:\\WORK\\SUB");return FRANK_ATTR_DIR;
    }
    if(!strcmp(p,"./FILE.TXT")){strcpy(out,"C:\\WORK\\FILE.TXT");return 0;}
    return -2;
}
int frank_fd_stat(void *b,const char *p,FrankFileInfo *info)
{
    (void)b;memset(info,0,sizeof *info);
    if(!strcmp(p,"./SUB")){info->attr=FRANK_ATTR_DIR;return 0;}
    if(strcmp(p,"./FILE.TXT") && strcmp(p,"C:\\WORK\\SUB\\ITEM.TXT"))return -2;
    info->size=17;info->date=(uint16_t)((44u<<9)|(2u<<5)|29u);
    info->time=(uint16_t)((12u<<11)|(34u<<5)|28u);return 0;
}
int frank_fd_find(void *b,const char *dir,uint8_t state[FRANK_DTA_SIZE],FrankFileInfo *info)
{
    (void)b;
    if(dir){state[0]=0;state[1]=(uint8_t)!strcmp(dir,"C:\\WORK\\SUB");}
    memset(info,0,sizeof *info);
    switch(state[0]++){
    case 0: strcpy(info->name,".");info->attr=FRANK_ATTR_DIR;return 0;
    case 1: strcpy(info->name,"..");info->attr=FRANK_ATTR_DIR;return 0;
    case 2: strcpy(info->name,state[1]?"ITEM.TXT":"FILE.TXT");info->size=17;return 0;
    case 3: if(!state[1]){strcpy(info->name,"SUB");info->attr=FRANK_ATTR_DIR;return 0;}break;
    }
    return -18;
}
int frank_fd_mkdir(void *b,const char *p){(void)b;return strcmp(p,"./NEWDIR")?-3:0;}
int frank_fd_rmdir(void *b,const char *p){(void)b;return strcmp(p,"./NEWDIR")?-3:0;}
static void directory_test(void)
{
    FrankStat st;
    assert(p_stat("FILE.TXT",&st)==0 && st.st_size==17 && st.st_mode==0100000);
    assert(st.st_mtime==1709210096LL); /* 2024-02-29 12:34:56 */
    assert(fat_seconds((uint16_t)((120u<<9)|(3u<<5)|1u),0)==4107542400LL); /* 2100-03-01 */
    assert(fat_seconds(0,0)==0);
    assert(p_stat("SUB",&st)==0 && st.st_mode==0040000);
    assert(p_access("missing",0)==-1 && fk_errno==FK_ENOENT);
    assert(p_mkdir("NEWDIR",0700)==0 && p_rmdir("NEWDIR")==0);
    PDIR *a=p_opendir("."),*b=p_opendir("SUB");assert(a&&b);
    FrankDirent *e=p_readdir(a);assert(e&&!strcmp(e->d_name,"FILE.TXT")&&e->d_type==8&&e->d_size==17);
    e=p_readdir(b);assert(e&&!strcmp(e->d_name,"ITEM.TXT"));
    e=p_readdir(a);assert(e&&!strcmp(e->d_name,"SUB")&&e->d_type==4);
    assert(!p_readdir(a)&&!p_readdir(b));
    PDIR *c=p_opendir("."),*d=p_opendir(".");assert(c&&d);
    assert(!p_opendir(".")&&fk_errno==FK_EMFILE);
    assert(p_closedir(a)==0&&p_closedir(b)==0&&p_closedir(c)==0&&p_closedir(d)==0);
    assert(p_closedir(a)==-1&&fk_errno==FK_EBADF);
    assert(!p_opendir("FILE.TXT")&&fk_errno==FK_ENOTDIR);
    char cwd[FRANK_PATH_MAX];assert(p_getcwd(cwd,sizeof cwd)&&!strcmp(cwd,"C:/WORK"));
    assert(p_chdir("SUB")==0 && p_getcwd(cwd,sizeof cwd)&&!strcmp(cwd,"C:/WORK/SUB"));
    assert(p_stat("ITEM.TXT",&st)==0&&st.st_size==17);
    assert(p_chdir("..")==0&&p_getcwd(cwd,sizeof cwd)&&!strcmp(cwd,"C:/WORK"));
    assert(!p_getcwd(cwd,1)&&fk_errno==FK_ERANGE);
    char *copy=p_strdup("abc");assert(copy&&!strcmp(copy,"abc"));arm_native_app_free(copy);
}
static int nested(void *unused)
{
    (void)unused;
    assert(fk_errno==0);
    assert(p_fopen("missing","rb")==NULL && fk_errno==FK_ENOENT);
    PFILE *f=p_fopen("nested.tmp","wb");assert(f);assert(p_fputs("nested",f)==0);
    return 7; /* intentionally leave open */
}
static int body(void *unused)
{
    (void)unused;
    char full[FRANK_PATH_MAX];
    assert(strcmp(app_path("file.tmp",full),"./file.tmp")==0);
    assert(strcmp(app_path("C:/file.tmp",full),"C:/file.tmp")==0);
    assert(strcmp(app_path("/file.tmp",full),"/file.tmp")==0);
    assert(*(PFILE **)frank_stdio_lookup("__fk_stdout")==fk_stdout);
    assert((int *)frank_stdio_lookup("errno")==&fk_errno);
    assert(p_printf("%s\n","a") == 2);
    assert(p_fprintf(fk_stderr,"%s\r\n","b") == 3);
    unsigned char a[8205],b[8205];
    for(size_t i=0;i<sizeof a;i++)a[i]=(unsigned char)(i*13u+7u);
    PFILE *f=p_fopen("file.tmp","wb+");assert(f);
    assert(p_fwrite(a,1,sizeof a,f)==sizeof a);
    assert(p_fflush(f)==0 && p_ftell(f)==sizeof a);
    assert(p_fseek(f,0,SEEK_SET)==0);
    assert(p_fgetc(f)==7 && p_ungetc(7,f)==7 && p_ftell(f)==0);
    assert(p_fread(b,1,sizeof b,f)==sizeof b && !memcmp(a,b,sizeof a));
    assert(p_fgetc(f)==EOF && p_feof(f) && !p_ferror(f));
    assert(p_fseek(f,-1,SEEK_END)==0 && !p_feof(f) && p_fgetc(f)==a[sizeof a-1]);
    assert(p_fclose(f)==0);
    f=p_fopen("file.tmp","rt");assert(f);
    assert(p_fread(b,1,sizeof b,f)==sizeof b && !memcmp(a,b,sizeof a));
    assert(p_fclose(f)==0);
    f=p_fopen("file.tmp","r+t");assert(f && f->readable && f->writable);
    assert(p_fclose(f)==0);
    assert(!p_fopen("file.tmp","rbt") && fk_errno==FK_EINVAL);
    assert(!p_fopen("file.tmp","rtt") && fk_errno==FK_EINVAL);
    f=p_fopen("file.tmp","ab");assert(f);assert(p_fseek(f,0,SEEK_SET)==0);
    assert(p_fputc('X',f)=='X' && p_ftell(f)==sizeof a+1 && p_fclose(f)==0);
    assert(p_rename("file.tmp","new.tmp")==0);
    f=p_fopen("new.tmp","rb");assert(f);assert(p_fseek(f,-1,SEEK_END)==0 && p_fgetc(f)=='X');
    assert(p_fputc('Q',f)==EOF && p_ferror(f));p_clearerr(f);assert(!p_ferror(f));
    assert(p_fclose(f)==0 && p_remove("new.tmp")==0);
    assert(p_fopen("new.tmp","rb")==NULL && fk_errno==FK_ENOENT);
    PFILE *saved=fk_stdout;fk_errno=123;
    assert(frank_stdio_run(nested,NULL,"./NEST.COM")==7);
    assert(fk_stdout==saved && fk_errno==123 && p_remove("nested.tmp")==0);
    PFILE *files[8];char name[32];
    for(int i=0;i<8;i++){snprintf(name,sizeof name,"many%d.tmp",i);files[i]=p_fopen(name,"wb");assert(files[i]);}
    assert(!p_fopen("extra.tmp","wb") && fk_errno==FK_EMFILE);
    for(int i=0;i<8;i++){assert(p_fclose(files[i])==0);snprintf(name,sizeof name,"many%d.tmp",i);assert(p_remove(name)==0);}
    directory_test();
    return 42;
}
int main(void)
{
    handles[0]=tmpfile();handles[1]=tmpfile();handles[2]=tmpfile();assert(handles[0]&&handles[1]&&handles[2]);
    assert(frank_stdio_run(body,NULL,"./MAIN.COM")==42);
    assert(!active && !fk_stdout && low_allocs==2 && low_frees==2);
    for(int i=3;i<32;i++)assert(!handles[i]);
    char b[8]={0};rewind(handles[1]);assert(fread(b,1,3,handles[1])==3&&!memcmp(b,"a\r\n",3));
    rewind(handles[2]);assert(fread(b,1,3,handles[2])==3&&!memcmp(b,"b\r\n",3));
    for(int i=0;i<3;i++)fclose(handles[i]);
    puts("Frank stdio host test OK");return 0;
}
