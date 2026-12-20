// SPDX-License-Identifier: MIT
#include <assert.h>
#include <stdio.h>
#include "lp_pair.h"
static unsigned feed(lp_reader_t *st, const char *text) {
    unsigned count=0;
    while (*text) if (lp_receive(st,*text++)) count++;
    return count;
}
int main(void) {
    lp_reader_t a = {0}, b = {0};
    assert(feed(&a,"LP-P")==0);
    assert(feed(&b,"AIR?\n")==0);
    assert(feed(&a,"AIR?\r\n")==1);
    assert(feed(&a,"noiseLP-PAIR?\nLP-PAIR?garbage\n")==0);
    assert(feed(&a,"LP-PAIR?\nLP-PAIR?\n")==2);
    for(int n=0;n<65535;n++) assert(!lp_receive(&a, 'x'));
    assert(feed(&a,"\nLP-PAIR?\n")==1);
    uint8_t buf[12]; char code[13]; char id[49]={0};
    assert(!lp_identity_valid(id));
    for (int first=0;first<256;first++) {
        for (int i=0;i<12;i++) buf[i]=(uint8_t)(first+i);
        lp_code(buf,code);
        assert(strlen(code)==12 && strspn(code,"ABCDEFGHJKLMNPQRSTUVWXYZ23456789")==12);
        lp_identity(id,buf);
        assert(lp_identity_valid(id));
        id[20]='\r'; assert(!lp_identity_valid(id));
        id[27]='X'; assert(!lp_identity_valid(id));
    }
    puts("PASS: isolated USB request parser, rejected noise, setup format and device identifiers");
    return 0;
}
