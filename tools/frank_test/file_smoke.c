/* Frank stdio smoke test. Build with frank-dev/tools/fkcc or the standalone
 * ARM compiler; no FDOS headers or private CRT are required. */
typedef __SIZE_TYPE__ size_t;
typedef struct __fk_file FILE;
extern FILE *__fk_stdin, *__fk_stdout, *__fk_stderr;
extern int errno;
extern int printf(const char *, ...), fprintf(FILE *, const char *, ...);
extern FILE *fopen(const char *, const char *);
extern int fclose(FILE *), fflush(FILE *), fseek(FILE *,long,int);
extern long ftell(FILE *);
extern size_t fread(void *,size_t,size_t,FILE *), fwrite(const void *,size_t,size_t,FILE *);
extern int fgetc(FILE *), ungetc(int,FILE *), feof(FILE *), ferror(FILE *);
extern int remove(const char *), rename(const char *,const char *);
extern void exit(int) __attribute__((noreturn));
#define CHECK(x, n) do { if (!(x)) { fprintf(__fk_stderr,"FAIL %d errno=%d\n",n,errno); return n; } } while(0)
static unsigned char data[8205];
int main(int argc,char **argv)
{
    CHECK(__fk_stdin && __fk_stdout && __fk_stderr,1);
    printf("Frank stdio stage 2a\n");
    for (unsigned i=0;i<sizeof data;i++) data[i]=(unsigned char)(i*13u+7u);
    FILE *f=fopen("FKIO.TMP","wb+"); CHECK(f,2);
    CHECK(fwrite(data,1,sizeof data,f)==sizeof data,3);
    CHECK(ftell(f)==(long)sizeof data && fflush(f)==0,4);
    CHECK(fseek(f,0,0)==0,5);
    int c=fgetc(f); CHECK(c==7 && ungetc(c,f)==c && ftell(f)==0,6);
    CHECK(fread(data,1,sizeof data,f)==sizeof data,7);
    for(unsigned i=0;i<sizeof data;i++) CHECK(data[i]==(unsigned char)(i*13u+7u),8);
    CHECK(fgetc(f)==-1 && feof(f) && !ferror(f),9);
    CHECK(fseek(f,-1,2)==0 && !feof(f),10);
    CHECK(fgetc(f)==data[sizeof data-1] && fclose(f)==0,11);
    f=fopen("FKIO.TMP","ab"); CHECK(f,12);
    CHECK(fseek(f,0,0)==0 && fwrite("X",1,1,f)==1,13);
    CHECK(ftell(f)==(long)sizeof data+1 && fclose(f)==0,14);
    (void)remove("FKIO2.TMP");
    CHECK(rename("FKIO.TMP","FKIO2.TMP")==0,15);
    f=fopen("FKIO2.TMP","rb"); CHECK(f,16);
    CHECK(fseek(f,-1,2)==0 && fgetc(f)=='X',17);
    CHECK(fclose(f)==0 && remove("FKIO2.TMP")==0,18);
    errno=0; CHECK(fopen("FKIO2.TMP","rb")==0 && errno==2,19);
    fprintf(__fk_stdout,"Frank file I/O OK (%u bytes + append)\n",(unsigned)sizeof data);
    if(argc>1 && argv[1][0]=='x') {
        f=fopen("FKEXIT.TMP","wb"); CHECK(f,20);
        CHECK(fwrite("exit",1,4,f)==4,21);
        printf("exit(43), leaving a file open\n");
        exit(43);
    }
    return 42;
}
