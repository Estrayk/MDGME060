/* Read-only gzip success, corruption and truncation checks. MIT. */
#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
static void check(int ok,const char*s){if(!ok){fprintf(stderr,"FAIL gzip: %s\n",s);exit(1);}}
static int read_all(const char*path){char b[1024];int n,err;gzFile f=gzopen(path,"rb");check(f!=NULL,"open");while((n=gzread(f,b,sizeof b))>0){}gzerror(f,&err);int closed=gzclose(f);return n>=0&&err==Z_OK&&closed==Z_OK;}
int main(void){
    unsigned char b[512];FILE*f=fopen("tests/dac.vgz","rb");check(f!=NULL,"fixture");size_t n=fread(b,1,sizeof b,f);fclose(f);check(n>20&&n<sizeof b,"size");
    check(read_all("tests/dac.vgz"),"valid VGZ");check(read_all("tests/dac.vgm"),"plain VGM");
    b[n-8]^=1;f=fopen("build/clean-host/bad-crc.vgz","wb");check(f!=NULL,"write fixture");check(fwrite(b,1,n,f)==n,"fixture write");fclose(f);check(!read_all("build/clean-host/bad-crc.vgz"),"CRC rejected");
    b[n-8]^=1;f=fopen("build/clean-host/short.vgz","wb");check(f!=NULL,"truncate fixture");check(fwrite(b,1,n-12,f)==n-12,"truncate write");fclose(f);check(!read_all("build/clean-host/short.vgz"),"truncation rejected");
    check(gzopen("build/clean-host/unsupported.gz","wb")==NULL,"gzip writer disabled");
    puts("PASS read-only zlib: VGM, VGZ, CRC error, truncation, writer disabled");return 0;
}
