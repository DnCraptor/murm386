/* Frank directory/stat ABI smoke test; build with frank-dev/tools/fkcc.
 * Use a writable directory without FKDIR2B. No native FDOS CRT is needed. */
typedef __SIZE_TYPE__ size_t;
typedef struct __fk_file FILE;
typedef struct __fk_dir DIR;
struct stat { long st_size; int st_mode; long long st_mtime; };
struct dirent { char d_name[256]; unsigned char d_type; long d_size; };
extern int errno;
extern FILE *__fk_stderr;
extern FILE *fopen(const char *,const char *);
extern int fclose(FILE *), fprintf(FILE *,const char *,...), printf(const char *,...);
extern int stat(const char *,struct stat *), mkdir(const char *,int), rmdir(const char *);
extern int chdir(const char *), access(const char *,int), remove(const char *);
extern char *getcwd(char *,size_t), *strdup(const char *);
extern void free(void *);
extern int strcmp(const char *,const char *);
extern size_t fwrite(const void *,size_t,size_t,FILE *);
extern DIR *opendir(const char *);
extern struct dirent *readdir(DIR *);
extern int closedir(DIR *);
#define CHECK(x,n) do {if(!(x)){fprintf(__fk_stderr,"FAIL %d errno=%d\n",n,errno);return n;}}while(0)
int main(void)
{
    char orig[256],cwd[256];struct stat st;
    CHECK(getcwd(orig,sizeof orig),1);
    printf("Frank directory stage 2b cwd=%s\n",orig);
    CHECK(mkdir("FKDIR2B",0700)==0,2);
    CHECK(stat("FKDIR2B",&st)==0&&st.st_mode==0040000,3);
    CHECK(chdir("FKDIR2B")==0&&getcwd(cwd,sizeof cwd)&&strcmp(orig,cwd),4);
    FILE *f=fopen("SHORT.TXT","wb");CHECK(f,5);
    CHECK(fwrite("hello",1,5,f)==5&&fclose(f)==0,6);
    f=fopen("long filename.txt","wb");CHECK(f,7);
    CHECK(fwrite("longname",1,8,f)==8&&fclose(f)==0,8);
    CHECK(stat("SHORT.TXT",&st)==0&&st.st_mode==0100000&&st.st_size==5,9);
    CHECK(stat("long filename.txt",&st)==0&&st.st_mode==0100000&&st.st_size==8,10);
    printf("long filename size=%ld mtime=%lld\n",st.st_size,st.st_mtime);
    CHECK(access("long filename.txt",0)==0,11);
    DIR *a=opendir("."),*b=opendir(".");CHECK(a&&b,12);
    unsigned n=0,short_seen=0,long_seen=0;
    for(;;){
        struct dirent *ea=readdir(a),*eb=readdir(b);
        CHECK((ea!=0)==(eb!=0),13);
        if(!ea)break;
        CHECK(!strcmp(ea->d_name,eb->d_name)&&ea->d_type==8&&eb->d_type==8&&ea->d_size==eb->d_size,14);
        CHECK(stat(ea->d_name,&st)==0&&st.st_size==ea->d_size,15);
        if(ea->d_size==5)++short_seen;
        if(ea->d_size==8)++long_seen;
        printf("%s %ld bytes\n",ea->d_name,ea->d_size);
        ++n;
    }
    CHECK(n==2&&short_seen==1&&long_seen==1,16);
    CHECK(closedir(a)==0&&closedir(b)==0,17);
    char *copy=strdup(cwd);CHECK(copy&&!strcmp(copy,cwd),18);free(copy);
    CHECK(remove("SHORT.TXT")==0&&remove("long filename.txt")==0,19);
    CHECK(chdir("..")==0&&getcwd(cwd,sizeof cwd)&&!strcmp(orig,cwd),20);
    CHECK(rmdir("FKDIR2B")==0,21);
    errno=0;CHECK(stat("FKDIR2B",&st)==-1&&errno==2,22);
    printf("Frank directory/stat OK\n");return 42;
}
