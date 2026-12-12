/* Decisive joint search: enumerate key (32-bit), and require that ONE seed
 * explains both NS2 samples. sp1 and sp2 are separated by 183*ADD; for each key
 * the mask oracle fixes sp1 (via st = sp + ~key), so we can invert the mask to
 * get st directly when we know all 8 output bytes... we only know 8 low bytes of
 * 8 outputs, so instead we scan st over a 2^32 window around the expected value
 * derived from the known seed, and derive the key from st - sp1.
 *
 * For each st in [sp_known - 2^31, sp_known + 2^31):
 *   key = ~(st - sp1), check mask1(st) and mask2(st + 183*ADD)
 *   report the implied seed = sp1 - ADD  (n=1 for sample 1)
 */
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>

#define ADD  UINT64_C(0x9E3779B97F4A7C15)
#define MUL1 UINT64_C(0xBF58476D1CE4E5B9)
#define MUL2 UINT64_C(0x94D049BB133111EB)
#define SEED UINT64_C(0x7DA24A9E1479F3D7)
#define DIFF ((uint64_t)183*ADD)

static inline uint64_t nxt(uint64_t *s){ *s+=ADD; uint64_t z=*s;
    z=(z^(z>>30))*MUL1; z=(z^(z>>27))*MUL2; return z^(z>>31); }
static int mask_ok(uint64_t st, const uint8_t *t){
    /* st is the state AFTER the 16 skips, i.e. just before first mask output */
    uint64_t s=st;
    for(int i=0;i<8;i++) if((uint8_t)nxt(&s)!=t[i]) return 0;
    return 1;
}
int main(void){
    static const uint8_t t1[8]={0x27,0xe8,0x05,0x31,0xc3,0x57,0x0b,0x8a};
    static const uint8_t t2[8]={0x2a,0x1b,0xee,0x71,0xcb,0xbc,0x20,0x83};
    uint64_t sp1=SEED+ADD; /* n=1 for sample 1 */
    /* st = sp1 + ~key + 16*ADD */
    uint64_t center=sp1+(uint64_t)16*ADD; /* key=0 */
    int64_t range=(int64_t)1<<32;
    printf("center=0x%"PRIx64" diff=0x%"PRIx64"\n",center,DIFF);
    for(int64_t d=-range; d<range; ++d){
        uint64_t st=center+(uint64_t)d; /* = sp1 + 16*ADD + ~key, so ~key = d */
        if(mask_ok(st,t1) && mask_ok(st+DIFF,t2)){
            uint64_t notkey=(uint64_t)d;
            uint64_t key=~notkey;
            printf("MATCH: ~key=0x%"PRIx64" key=0x%"PRIx64" (%"PRIu64") st=0x%"PRIx64"\n",
                   notkey,key,key,st);
            return 0;
        }
    }
    printf("no match in +-2^32 around known-seed key=0 point\n");
    return 1;
}
