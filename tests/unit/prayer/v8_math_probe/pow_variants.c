#include <stdio.h>
#include <string.h>
#include <math.h>
#include "fdlibm_api.h"
static int eq(double a,double b){return memcmp(&a,&b,8)==0;}
int main(void){ FILE*f=fopen("cases.bin","rb"); double r[4]; long n[4]={0}, mm[4][5]={{0}};
 while(fread(r,8,4,f)==4){ if((int)r[0]!=7) continue; double x=r[1],y=r[2],e=r[3]; int k=(int)y; if(k<0||k>3) {printf("y=%g\n",y);continue;}
  n[k]++; double xx=x*x; double c1=xx*x; long double L=(long double)x*x*x; double c2=(double)L; double g=pow(x,y); double fd=mithnah_fdlibm_pow(x,y);
  double cr; { /* exact: x*x = xx + e1 (fma), then (xx+e1)*x */ double e1=fma(x,x,-xx); double p=xx*x; double e2=fma(xx,x,-p); cr=p+(e2+e1*x);} 
  if(!eq(e,c1))mm[k][0]++; if(!eq(e,c2))mm[k][1]++; if(!eq(e,g))mm[k][2]++; if(!eq(e,fd))mm[k][3]++; if(!eq(e,cr))mm[k][4]++; }
 for(int k=2;k<4;k++) printf("y=%d n=%ld  vs x*x*x:%ld longdouble:%ld glibc:%ld fdlibm:%ld dd-correct:%ld\n",k,n[k],mm[k][0],mm[k][1],mm[k][2],mm[k][3],mm[k][4]); }
