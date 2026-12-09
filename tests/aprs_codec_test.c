#include "../app/aprs_codec.h"
#include <assert.h>
#include <stdio.h>
int main(void){uint8_t b[128];size_t i;assert(APRS_SelfTest());assert(APRS_RxSelfTest());assert(!APRS_BuildMessage(b,128,"N0CALL",0,"BAD-16","hi"));assert(!APRS_BuildMessage(b,29,"N0CALL",0,"N0CALL","hi"));size_t n=APRS_BuildMessage(b,128,"N0CALL",0,"N0CALL","hi");assert(n==31);assert(APRS_ValidUI(b,n,&i)&&i==16);for(size_t j=0;j<n;j++)assert(!APRS_ValidUI(b,j,0));puts("APRS codec tests OK");}
