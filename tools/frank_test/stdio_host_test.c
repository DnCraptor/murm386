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
