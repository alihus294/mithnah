#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "fdlibm_api.h"
int main(void){ FILE*f=fopen("cases.bin","rb"); double r[4]; long n=0, bad[8]={0}, cnt[8]={0}, badstd[8]={0};
 const char*nm[]={"sin","cos","tan","asin","acos","atan","atan2","pow"};
 while(fread(r,sizeof(double),4,f)==4){ int i=(int)r[0]; double a=r[1],b=r[2],e=r[3],g,s;
  switch(i){case 0:g=mithnah_fdlibm_sin(a);s=sin(a);break;case 1:g=mithnah_fdlibm_cos(a);s=cos(a);break;case 2:g=mithnah_fdlibm_tan(a);s=tan(a);break;
  case 3:g=mithnah_fdlibm_asin(a);s=asin(a);break;case 4:g=mithnah_fdlibm_acos(a);s=acos(a);break;case 5:g=mithnah_fdlibm_atan(a);s=atan(a);break;
  case 6:g=mithnah_fdlibm_atan2(a,b);s=atan2(a,b);break;default:g=mithnah_fdlibm_pow(a,b);s=pow(a,b);}
  cnt[i]++; if(memcmp(&g,&e,8)&&!(g!=g&&e!=e)){ if(bad[i]<3) printf("DIFF %s(%.17g,%.17g) v8=%.17g fdlibm=%.17g\n",nm[i],a,b,e,g); bad[i]++;}
  if(memcmp(&s,&e,8)&&!(s!=s&&e!=e)) badstd[i]++; n++; }
 for(int i=0;i<8;i++) printf("%-6s n=%ld fdlibm_vs_v8_diff=%ld glibc_vs_v8_diff=%ld\n",nm[i],cnt[i],bad[i],badstd[i]); return 0; }
